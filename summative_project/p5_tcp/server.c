/*
 * server.c - Concurrent TCP University Event Registration Server
 * Linux Programming Summative, Project 5
 *
 * Concurrency model: thread-per-client. The main thread accepts
 * connections; each accepted socket gets a heap-allocated Client record and
 * its own detached POSIX thread that speaks the line protocol (common.h).
 *
 * Shared state and how it is protected
 *   events[]          - capacity / registered list of each event.
 *                       Protected by events_lock. A registration is ONE
 *                       critical section: exists? -> duplicate? -> full? ->
 *                       append + count++ + persist. Check and update happen
 *                       under the same lock, so there is no time-of-check /
 *                       time-of-use (TOCTOU) window: two students racing for
 *                       the last seat are serialised and exactly one wins.
 *   client list       - linked list of connected clients, protected by
 *                       clients_lock (used for the "Active clients" log and
 *                       for waking every client on shutdown).
 *   log output        - log_lock, so log lines never interleave.
 *   students[]        - loaded once before any thread starts and never
 *                       modified afterwards -> read-only, needs no lock.
 *
 * Rule: no mutex is ever held across send()/recv(). Data is copied out
 * under the lock, the lock is released, then the network I/O happens. A slow
 * or dead client can therefore never block other clients' registrations.
 *
 * Lock order (when nested): events_lock -> log_lock, clients_lock -> log_lock.
 * events_lock and clients_lock are never held together.
 *
 * Usage: ./server [port] [-s students.txt] [-d registrations.txt]
 *                 [-t idle_timeout_s] [-r]
 *        -r resets (truncates) the persistent registration file at startup.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ctype.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "common.h"

#define DEFAULT_PORT        8080
#define BACKLOG             64
#define MAX_STUDENTS        256
#define ID_LEN              16
#define MAX_EVENT_CAPACITY  32
#define MAX_AUTH_ATTEMPTS   3
#define DEFAULT_IDLE_S      120

/* ------------------------------------------------------------------ */
/* Data                                                                 */
/* ------------------------------------------------------------------ */

typedef struct {
    int         id;
    const char *name;
    int         capacity;
    int         registered;                         /* seats taken        */
    char        students[MAX_EVENT_CAPACITY][ID_LEN];  /* who holds them  */
} Event;

static Event events[] = {
    { 101, "AI Workshop",           5, 0, {{0}} },
    { 102, "Cybersecurity Seminar", 4, 0, {{0}} },
    { 103, "Research Conference",   6, 0, {{0}} },
};
#define NUM_EVENTS ((int)(sizeof events / sizeof events[0]))
static pthread_mutex_t events_lock = PTHREAD_MUTEX_INITIALIZER;

typedef struct Client {
    int            fd;
    int            conn_id;
    char           addr[64];          /* "ip:port" of the peer            */
    char           student[ID_LEN];   /* empty until authenticated        */
    struct Client *next;
} Client;

static Client         *clients_head  = NULL;
static int             clients_count = 0;
static int             next_conn_id  = 1;
static pthread_mutex_t clients_lock  = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  clients_empty = PTHREAD_COND_INITIALIZER;

static char  students[MAX_STUDENTS][ID_LEN];       /* read-only after load */
static int   num_students = 0;

static FILE *reg_file = NULL;          /* persistent storage (events_lock) */
static int   idle_timeout_s = DEFAULT_IDLE_S;

static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile sig_atomic_t g_stop = 0;

/* ------------------------------------------------------------------ */
/* Logging                                                              */
/* ------------------------------------------------------------------ */

/* Timestamped, thread-safe server log line. */
static void log_msg(const char *fmt, ...)
{
    struct timespec ts;
    struct tm tm;
    char stamp[32];
    va_list ap;

    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm);
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tm);

    pthread_mutex_lock(&log_lock);
    printf("[%s.%03ld] ", stamp, ts.tv_nsec / 1000000L);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
    pthread_mutex_unlock(&log_lock);
}

/* ------------------------------------------------------------------ */
/* Students (authentication)                                            */
/* ------------------------------------------------------------------ */

static int valid_id_syntax(const char *s)
{
    size_t n = strlen(s);
    if (n == 0 || n >= ID_LEN)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)s[i]))
            return 0;
    return 1;
}

static void load_students(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[128];

    if (f == NULL) {
        perror(path);
        fprintf(stderr, "cannot load the registered student list - exiting\n");
        exit(EXIT_FAILURE);
    }
    while (fgets(line, sizeof line, f) && num_students < MAX_STUDENTS) {
        line[strcspn(line, " \t\r\n#")] = '\0';     /* trim, allow comments */
        if (valid_id_syntax(line))               /* guarantees len < ID_LEN */
            memcpy(students[num_students++], line, strlen(line) + 1);
    }
    fclose(f);
    log_msg("Loaded %d registered student IDs from %s", num_students, path);
}

static int is_registered_student(const char *id)
{
    for (int i = 0; i < num_students; i++)
        if (strcmp(students[i], id) == 0)
            return 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Events / registration (all under events_lock)                       */
/* ------------------------------------------------------------------ */

typedef enum { REG_OK, REG_DUPLICATE, REG_FULL, REG_NO_SUCH_EVENT } RegResult;

static Event *find_event(int id)            /* caller holds events_lock */
{
    for (int i = 0; i < NUM_EVENTS; i++)
        if (events[i].id == id)
            return &events[i];
    return NULL;
}

/* Apply one registration. Caller MUST hold events_lock. */
static RegResult register_locked(int event_id, const char *student, int *seat,
                                 int *capacity, const char **name)
{
    Event *e = find_event(event_id);
    if (e == NULL)
        return REG_NO_SUCH_EVENT;
    *name = e->name;
    *capacity = e->capacity;
    for (int i = 0; i < e->registered; i++)          /* duplicate check */
        if (strcmp(e->students[i], student) == 0)
            return REG_DUPLICATE;
    if (e->registered >= e->capacity)                /* capacity check  */
        return REG_FULL;
    snprintf(e->students[e->registered], ID_LEN, "%s", student);
    e->registered++;                                 /* update          */
    *seat = e->registered;
    return REG_OK;
}

/* Thread-facing registration: one atomic critical section including the
 * persistence write, so file and memory can never disagree. */
static RegResult register_student(int event_id, const char *student, int *seat,
                                  int *capacity, const char **name)
{
    pthread_mutex_lock(&events_lock);
    RegResult r = register_locked(event_id, student, seat, capacity, name);
    if (r == REG_OK && reg_file != NULL) {
        fprintf(reg_file, "%d %s\n", event_id, student);
        fflush(reg_file);
    }
    pthread_mutex_unlock(&events_lock);
    return r;
}

/* Reload previous registrations at startup (single-threaded). */
static void load_registrations(const char *path, int reset)
{
    if (!reset) {
        FILE *f = fopen(path, "r");
        int eid, loaded = 0, skipped = 0;
        char sid[64];
        if (f != NULL) {
            while (fscanf(f, "%d %63s", &eid, sid) == 2) {
                int seat, cap;
                const char *name;
                if (is_registered_student(sid) &&
                    register_locked(eid, sid, &seat, &cap, &name) == REG_OK)
                    loaded++;
                else
                    skipped++;
            }
            fclose(f);
            log_msg("Restored %d registrations from %s (%d invalid lines skipped)",
                    loaded, path, skipped);
        }
    }
    reg_file = fopen(path, reset ? "w" : "a");
    if (reg_file == NULL) {
        perror(path);
        log_msg("WARNING: persistence disabled (cannot open %s)", path);
    } else if (reset) {
        log_msg("Registration storage %s reset", path);
    }
}

static void print_event_table(const char *title)
{
    pthread_mutex_lock(&events_lock);
    pthread_mutex_lock(&log_lock);
    printf("\n=== %s ===\n", title);
    printf("%-5s %-24s %8s %10s  %s\n", "ID", "Event", "Capacity", "Registered", "Students");
    for (int i = 0; i < NUM_EVENTS; i++) {
        printf("%-5d %-24s %8d %10d  ", events[i].id, events[i].name,
               events[i].capacity, events[i].registered);
        for (int j = 0; j < events[i].registered; j++)
            printf("%s%s", j ? "," : "", events[i].students[j]);
        printf("%s\n", events[i].registered ? "" : "-");
    }
    putchar('\n');
    fflush(stdout);
    pthread_mutex_unlock(&log_lock);
    pthread_mutex_unlock(&events_lock);
}

/* ------------------------------------------------------------------ */
/* Connected-client list                                                */
/* ------------------------------------------------------------------ */

/* Log the active client list. Caller holds clients_lock. */
static void log_active_locked(void)
{
    char buf[1024];
    size_t off = 0;
    buf[0] = '\0';
    for (Client *c = clients_head; c != NULL && off < sizeof buf - 64; c = c->next)
        off += (size_t)snprintf(buf + off, sizeof buf - off, "%s#%d:%s", off ? " " : "",
                                c->conn_id, c->student[0] ? c->student : "(unauth)");
    log_msg("Active clients: %d [%s]", clients_count, buf);
}

static void clients_add(Client *c)
{
    pthread_mutex_lock(&clients_lock);
    c->conn_id = next_conn_id++;
    c->next = clients_head;
    clients_head = c;
    clients_count++;
    log_msg("conn #%d connected from %s", c->conn_id, c->addr);
    log_active_locked();
    pthread_mutex_unlock(&clients_lock);
}

static void clients_remove(Client *c, const char *reason)
{
    pthread_mutex_lock(&clients_lock);
    for (Client **pp = &clients_head; *pp != NULL; pp = &(*pp)->next) {
        if (*pp == c) {
            *pp = c->next;
            clients_count--;
            break;
        }
    }
    log_msg("conn #%d (%s) disconnected: %s", c->conn_id,
            c->student[0] ? c->student : "unauthenticated", reason);
    log_active_locked();
    /* close while still holding clients_lock: the shutdown code only calls
     * shutdown() on fds that are in the list, so it can never touch an fd
     * number that has already been closed and reused. */
    close(c->fd);
    if (clients_count == 0)
        pthread_cond_broadcast(&clients_empty);
    pthread_mutex_unlock(&clients_lock);
}

/* ------------------------------------------------------------------ */
/* Per-client protocol handling                                         */
/* ------------------------------------------------------------------ */

static int reply(Client *c, const char *fmt, ...)
{
    char out[MAX_LINE * 2];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out, sizeof out - 1, fmt, ap);
    va_end(ap);
    if (n < 0)
        return -1;
    if ((size_t)n > sizeof out - 2)
        n = (int)sizeof out - 2;
    out[n++] = '\n';
    return send_all(c->fd, out, (size_t)n);
}

/* Snapshot the events under the lock, then send without holding it. */
static int send_event_list(Client *c)
{
    Event snap[NUM_EVENTS];
    char out[2048];
    size_t off = 0;

    pthread_mutex_lock(&events_lock);
    memcpy(snap, events, sizeof snap);
    pthread_mutex_unlock(&events_lock);

    off += (size_t)snprintf(out + off, sizeof out - off, "OK EVENTS %d\n", NUM_EVENTS);
    for (int i = 0; i < NUM_EVENTS; i++)
        off += (size_t)snprintf(out + off, sizeof out - off, "EVENT %d|%s|%d|%d|%d\n",
                                snap[i].id, snap[i].name, snap[i].capacity,
                                snap[i].registered, snap[i].capacity - snap[i].registered);
    off += (size_t)snprintf(out + off, sizeof out - off, "END\n");
    return send_all(c->fd, out, off);
}

static int send_my_events(Client *c)
{
    char ids[128] = "";
    size_t off = 0;
    pthread_mutex_lock(&events_lock);
    for (int i = 0; i < NUM_EVENTS; i++)
        for (int j = 0; j < events[i].registered; j++)
            if (strcmp(events[i].students[j], c->student) == 0)
                off += (size_t)snprintf(ids + off, sizeof ids - off, "%s%d",
                                        off ? "," : "", events[i].id);
    pthread_mutex_unlock(&events_lock);
    return reply(c, "OK MYEVENTS %s", off ? ids : "-");
}

static void handle_register(Client *c, const char *arg)
{
    char *end;
    long eid = strtol(arg, &end, 10);
    int seat = 0, cap = 0;
    const char *name = "?";

    if (*arg == '\0' || *end != '\0') {
        reply(c, "ERR BAD_REQUEST usage: REGISTER <event_id>");
        return;
    }
    RegResult r = register_student((int)eid, c->student, &seat, &cap, &name);
    switch (r) {        /* lock already released - now do the network I/O */
    case REG_OK:
        log_msg("conn #%d %s REGISTERED for %ld %s (seat %d/%d)", c->conn_id,
                c->student, eid, name, seat, cap);
        reply(c, "OK REGISTERED %ld %s registered for %s (seat %d of %d)", eid,
              c->student, name, seat, cap);
        break;
    case REG_DUPLICATE:
        log_msg("conn #%d %s DUPLICATE for %ld", c->conn_id, c->student, eid);
        reply(c, "ERR DUPLICATE %s is already registered for event %ld (%s)",
              c->student, eid, name);
        break;
    case REG_FULL:
        log_msg("conn #%d %s REJECTED (FULL) for %ld", c->conn_id, c->student, eid);
        reply(c, "ERR FULL event %ld (%s) is full (%d of %d seats taken)", eid, name,
              cap, cap);
        break;
    case REG_NO_SUCH_EVENT:
        log_msg("conn #%d %s NO_SUCH_EVENT %ld", c->conn_id, c->student, eid);
        reply(c, "ERR NO_SUCH_EVENT event %ld does not exist", eid);
        break;
    }
}

static void *client_thread(void *arg)
{
    Client *c = arg;
    LineReader lr;
    char line[MAX_LINE];
    const char *reason = "client sent QUIT";
    int auth_failures = 0;

    lr_init(&lr, c->fd);
    if (reply(c, "OK WELCOME University Event Registration Server") < 0) {
        clients_remove(c, "send failed");
        free(c);
        return NULL;
    }

    for (;;) {
        ssize_t n = read_line(&lr, line, sizeof line);
        if (n == -1) { reason = "connection closed by peer (unexpected disconnect)"; break; }
        if (n == -2) {
            reply(c, "ERR TIMEOUT idle for %d s, closing connection", idle_timeout_s);
            reason = "idle timeout";
            break;
        }
        if (n == -3) {
            reply(c, "ERR LINE_TOO_LONG closing connection");
            reason = "protocol violation (line too long)";
            break;
        }

        /* split "CMD arg" */
        char *cmd = line, *argp = line;
        while (*argp && *argp != ' ')
            argp++;
        if (*argp)
            *argp++ = '\0';
        while (*argp == ' ')
            argp++;

        if (strcasecmp(cmd, "QUIT") == 0) {
            reply(c, "OK BYE %s", c->student[0] ? c->student : "guest");
            break;
        } else if (strcasecmp(cmd, "AUTH") == 0) {
            if (c->student[0]) {
                reply(c, "ERR ALREADY_AUTHENTICATED logged in as %s", c->student);
            } else if (valid_id_syntax(argp) && is_registered_student(argp)) {
                /* c->student is also read by other threads (active-client
                 * log), so it is written under clients_lock. */
                pthread_mutex_lock(&clients_lock);
                memcpy(c->student, argp, strlen(argp) + 1);   /* len < ID_LEN checked */
                log_msg("conn #%d AUTH OK as %s", c->conn_id, c->student);
                log_active_locked();
                pthread_mutex_unlock(&clients_lock);
                reply(c, "OK AUTH %s authentication successful", c->student);
            } else {
                auth_failures++;
                log_msg("conn #%d AUTH FAILED for '%.20s' (attempt %d/%d)", c->conn_id,
                        argp, auth_failures, MAX_AUTH_ATTEMPTS);
                if (auth_failures >= MAX_AUTH_ATTEMPTS) {
                    reply(c, "ERR AUTH_FAILED unknown student ID '%.20s' - too many attempts, "
                             "closing connection", argp);
                    reason = "too many failed authentication attempts";
                    break;
                }
                reply(c, "ERR AUTH_FAILED unknown student ID '%.20s' (%d attempt(s) left)",
                      argp, MAX_AUTH_ATTEMPTS - auth_failures);
            }
        } else if (strcasecmp(cmd, "LIST") == 0 || strcasecmp(cmd, "REGISTER") == 0 ||
                   strcasecmp(cmd, "MYEVENTS") == 0) {
            if (!c->student[0]) {
                reply(c, "ERR NOT_AUTHENTICATED send AUTH <student_id> first");
            } else if (strcasecmp(cmd, "LIST") == 0) {
                send_event_list(c);
            } else if (strcasecmp(cmd, "MYEVENTS") == 0) {
                send_my_events(c);
            } else {
                handle_register(c, argp);
            }
        } else if (cmd[0] == '\0') {
            continue;                                      /* blank line */
        } else {
            reply(c, "ERR UNKNOWN_COMMAND '%.20s' (use AUTH, LIST, REGISTER, MYEVENTS, QUIT)",
                  cmd);
        }
    }

    /* Cleanup is identical for every exit path (QUIT, crash, timeout):
     * registrations already committed stay committed; nothing is held. */
    clients_remove(c, reason);
    free(c);
    return NULL;
}

/* ------------------------------------------------------------------ */
/* main: socket / bind / listen / accept loop                           */
/* ------------------------------------------------------------------ */

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;                     /* async-signal-safe: only set a flag */
}

static void usage(const char *prog)
{
    fprintf(stderr, "usage: %s [port] [-s students.txt] [-d registrations.txt] "
                    "[-t idle_timeout_s] [-r]\n", prog);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv)
{
    const char *students_path = "students.txt";
    const char *reg_path = "registrations.txt";
    int port = DEFAULT_PORT, reset = 0, opt;

    while ((opt = getopt(argc, argv, "s:d:t:rh")) != -1) {
        switch (opt) {
        case 's': students_path = optarg; break;
        case 'd': reg_path = optarg; break;
        case 't': idle_timeout_s = atoi(optarg); break;
        case 'r': reset = 1; break;
        default:  usage(argv[0]);
        }
    }
    if (optind < argc) {
        port = atoi(argv[optind]);
        if (port <= 0 || port > 65535)
            usage(argv[0]);
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    /* SIGPIPE ignored as a second line of defence (we also use MSG_NOSIGNAL).
     * SIGINT/SIGTERM only set g_stop; no SA_RESTART so poll() is interrupted. */
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    load_students(students_path);
    load_registrations(reg_path, reset);

    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) { perror("socket"); return EXIT_FAILURE; }
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(lfd, (struct sockaddr *)&addr, sizeof addr) < 0) { perror("bind"); return EXIT_FAILURE; }
    if (listen(lfd, BACKLOG) < 0) { perror("listen"); return EXIT_FAILURE; }

    log_msg("Server listening on port %d (idle timeout %d s, %d events)", port,
            idle_timeout_s, NUM_EVENTS);
    print_event_table("Events at startup");

    /* Worker threads inherit this blocked mask, so SIGINT/SIGTERM are always
     * delivered to the main thread (which leaves them unblocked). */
    sigset_t block, old;
    sigemptyset(&block);
    sigaddset(&block, SIGINT);
    sigaddset(&block, SIGTERM);

    while (!g_stop) {
        struct pollfd p = { .fd = lfd, .events = POLLIN, .revents = 0 };
        int pr = poll(&p, 1, 1000);          /* wake up regularly to see g_stop */
        if (pr < 0) {
            if (errno == EINTR) continue;
            perror("poll");
            break;
        }
        if (pr == 0)
            continue;

        struct sockaddr_in peer;
        socklen_t plen = sizeof peer;
        int cfd = accept(lfd, (struct sockaddr *)&peer, &plen);
        if (cfd < 0) {
            if (errno != EINTR)
                perror("accept");
            continue;
        }

        /* Each client gets its OWN heap block - never pass &loop_variable. */
        Client *c = calloc(1, sizeof *c);
        if (c == NULL) {
            close(cfd);
            continue;
        }
        c->fd = cfd;
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);
        snprintf(c->addr, sizeof c->addr, "%s:%d", ip, ntohs(peer.sin_port));

        /* Idle timeout: recv() fails with EAGAIN after idle_timeout_s. */
        struct timeval tv = { .tv_sec = idle_timeout_s, .tv_usec = 0 };
        setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

        clients_add(c);

        pthread_t tid;
        pthread_sigmask(SIG_BLOCK, &block, &old);
        int rc = pthread_create(&tid, NULL, client_thread, c);
        pthread_sigmask(SIG_SETMASK, &old, NULL);
        if (rc != 0) {
            log_msg("pthread_create failed: %s", strerror(rc));
            clients_remove(c, "server could not create thread");
            free(c);
            continue;
        }
        pthread_detach(tid);                  /* thread frees its own Client */
    }

    /* ---- graceful shutdown ---- */
    log_msg("Shutdown requested: closing listening socket and disconnecting clients");
    close(lfd);
    pthread_mutex_lock(&clients_lock);
    for (Client *c = clients_head; c != NULL; c = c->next)
        shutdown(c->fd, SHUT_RDWR);           /* their recv() returns 0 */
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += 5;
    while (clients_count > 0)
        if (pthread_cond_timedwait(&clients_empty, &clients_lock, &deadline) == ETIMEDOUT)
            break;
    int left = clients_count;
    pthread_mutex_unlock(&clients_lock);
    if (left > 0)
        log_msg("WARNING: %d client thread(s) still running at exit", left);

    print_event_table("Final registration table");
    pthread_mutex_lock(&events_lock);
    if (reg_file != NULL)
        fclose(reg_file);
    reg_file = NULL;
    pthread_mutex_unlock(&events_lock);
    log_msg("Server stopped cleanly");
    return EXIT_SUCCESS;
}
