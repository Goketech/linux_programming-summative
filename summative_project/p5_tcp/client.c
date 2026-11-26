/*
 * client.c - Event registration client (Project 5)
 *
 * Interactive:      ./client <host> <port>
 * Non-interactive:  ./client <host> <port> <STUDENT_ID> [EVENT_ID]
 *                   (authenticate, list events, optionally register once,
 *                    then quit - used by the automated test scripts)
 *
 * Exit codes: 0 success, 1 usage/connect error, 2 authentication failed,
 *             3 registration refused, 4 server closed the connection.
 */
#define _GNU_SOURCE
#include <netdb.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "common.h"

static int        sock = -1;
static LineReader lr;

/* Read one response line; on a dropped connection report it and exit. */
static void recv_line(char *out, size_t n)
{
    ssize_t r = read_line(&lr, out, n);
    if (r < 0) {
        printf("Server closed the connection.\n");
        if (sock >= 0)
            close(sock);
        exit(4);
    }
}

static void send_cmd(const char *fmt, const char *arg)
{
    char buf[MAX_LINE];
    int n = snprintf(buf, sizeof buf, fmt, arg);
    if (n < 0 || (size_t)n >= sizeof buf || send_all(sock, buf, (size_t)n) < 0) {
        printf("Server closed the connection.\n");
        exit(4);
    }
}

static int connect_to(const char *host, const char *port)
{
    struct addrinfo hints, *res, *ai;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    int rc = getaddrinfo(host, port, &hints, &res);
    if (rc != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(rc));
        return -1;
    }
    int fd = -1;
    for (ai = res; ai != NULL; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0)
            continue;
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0)
        perror("connect");
    return fd;
}

/* LIST: print the event table. */
static void show_events(void)
{
    char line[MAX_LINE];
    send_cmd("LIST\n", "");
    recv_line(line, sizeof line);
    if (strncmp(line, "OK EVENTS", 9) != 0) {
        printf("Could not list events: %s\n", line);
        return;
    }
    printf("\n  %-4s  %-24s %8s %10s\n", "ID", "Event", "Capacity", "Available");
    printf("  ----  ------------------------ -------- ----------\n");
    for (;;) {
        recv_line(line, sizeof line);
        if (strcmp(line, "END") == 0)
            break;
        int id, cap, reg, avail;
        char name[128];
        if (sscanf(line, "EVENT %d|%127[^|]|%d|%d|%d", &id, name, &cap, &reg, &avail) == 5)
            printf("  %-4d  %-24s %8d %10d%s\n", id, name, cap, avail,
                   avail == 0 ? "  (FULL)" : "");
    }
    printf("\n");
}

/* REGISTER: returns 1 on success, 0 otherwise. */
static int do_register(const char *event_id)
{
    char line[MAX_LINE];
    send_cmd("REGISTER %s\n", event_id);
    recv_line(line, sizeof line);
    if (strncmp(line, "OK REGISTERED", 13) == 0) {
        const char *msg = strchr(line + 14, ' ');
        printf("Registration successful: %s\n", msg ? msg + 1 : line);
        return 1;
    }
    if (strncmp(line, "ERR FULL", 8) == 0)
        printf("Registration failed - event unavailable: %s\n", line + 9);
    else if (strncmp(line, "ERR DUPLICATE", 13) == 0)
        printf("Registration failed - duplicate: %s\n", line + 14);
    else if (strncmp(line, "ERR NO_SUCH_EVENT", 17) == 0)
        printf("Registration failed - invalid event: %s\n", line + 18);
    else
        printf("Registration failed: %s\n", line);
    return 0;
}

static void quit_session(const char *student)
{
    char line[MAX_LINE];
    send_cmd("QUIT\n", "");
    if (read_line(&lr, line, sizeof line) < 0)
        line[0] = '\0';
    close(sock);
    printf("Registration session closed. Goodbye, %s.\n", student);
}

/* Read a trimmed line from stdin; returns 0 on EOF. */
static int prompt(const char *text, char *out, size_t n)
{
    printf("%s", text);
    fflush(stdout);
    if (fgets(out, (int)n, stdin) == NULL)
        return 0;
    out[strcspn(out, "\r\n")] = '\0';
    return 1;
}

int main(int argc, char **argv)
{
    char line[MAX_LINE], student[64] = "", choice[64];

    if (argc != 3 && argc != 4 && argc != 5) {
        fprintf(stderr, "usage: %s <host> <port> [STUDENT_ID [EVENT_ID]]\n", argv[0]);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    int interactive = (argc == 3);

    sock = connect_to(argv[1], argv[2]);
    if (sock < 0)
        return 1;
    lr_init(&lr, sock);
    recv_line(line, sizeof line);                     /* OK WELCOME ... */
    printf("Connected to %s:%s - %s\n", argv[1], argv[2],
           strncmp(line, "OK WELCOME ", 11) == 0 ? line + 11 : line);

    /* ---- authentication ---- */
    for (;;) {
        if (interactive) {
            if (!prompt("Enter your student ID: ", student, sizeof student)) {
                close(sock);
                return 2;
            }
        } else {
            snprintf(student, sizeof student, "%s", argv[3]);
        }
        if (strchr(student, ' ') || student[0] == '\0') {
            printf("Invalid student ID format.\n");
            if (!interactive) { close(sock); return 2; }
            continue;
        }
        send_cmd("AUTH %s\n", student);
        recv_line(line, sizeof line);
        if (strncmp(line, "OK AUTH", 7) == 0) {
            printf("Authentication successful. Welcome, %s!\n", student);
            break;
        }
        printf("Authentication failed: %s\n", strncmp(line, "ERR AUTH_FAILED ", 16) == 0
                                                 ? line + 16 : line);
        if (!interactive || strstr(line, "closing") != NULL) {
            close(sock);
            printf("Disconnected.\n");
            return 2;
        }
    }

    show_events();

    /* ---- non-interactive: register once and quit ---- */
    if (!interactive) {
        int rc = 0;
        if (argc == 5)
            rc = do_register(argv[4]) ? 0 : 3;
        quit_session(student);
        return rc;
    }

    /* ---- interactive menu ---- */
    for (;;) {
        printf("[1] List events  [2] Register for an event  [3] My registrations  [4] Quit\n");
        if (!prompt("Choice: ", choice, sizeof choice))
            break;                                    /* EOF on stdin = quit */
        if (strcmp(choice, "1") == 0) {
            show_events();
        } else if (strcmp(choice, "2") == 0) {
            char eid[32];
            if (!prompt("Event ID: ", eid, sizeof eid))
                break;
            do_register(eid);
        } else if (strcmp(choice, "3") == 0) {
            send_cmd("MYEVENTS\n", "");
            recv_line(line, sizeof line);
            printf("Your registrations: %s\n",
                   strncmp(line, "OK MYEVENTS ", 12) == 0 ? line + 12 : line);
        } else if (strcmp(choice, "4") == 0 || strcasecmp(choice, "q") == 0) {
            break;
        } else {
            printf("Please choose 1-4.\n");
        }
    }
    quit_session(student);
    return 0;
}
