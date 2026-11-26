/*
 * library.c - Multithreaded Library Book Reservation System
 * Linux Programming Summative, Project 4
 *
 * Classic bounded-buffer producer/consumer with a monitor:
 *   - PRODUCER (student) submits 15 reservations, one per second.
 *   - CONSUMER (library staff) takes one reservation at a time and spends
 *     3 seconds processing it: even book id -> APPROVED, odd -> REJECTED.
 *   - MONITOR prints a snapshot of the statistics every 4 seconds.
 *   - The shared queue is a circular buffer of capacity 5.
 *
 * Because the producer (1 s) is three times faster than the consumer (3 s),
 * the queue fills up and the producer is forced to block on the "not_full"
 * condition variable - this is visible in the log output.
 *
 * Synchronisation summary
 *   lib.lock       : ONE mutex protecting every shared field (the queue,
 *                    its head/tail/count, all counters and the done flags).
 *   lib.not_full   : signalled by the consumer after it removes an item;
 *                    the producer waits on it while count == CAPACITY.
 *   lib.not_empty  : signalled by the producer after it adds an item;
 *                    the consumer waits on it while count == 0.
 *   lib.finished   : broadcast once when all work is done; the monitor uses
 *                    it with pthread_cond_timedwait() as an interruptible
 *                    4-second "sleep", so it exits immediately at the end.
 *   log_lock       : a second mutex that only serialises printing.
 *                    Lock order is always lib.lock -> log_lock (never the
 *                    reverse), so the two mutexes can never deadlock.
 *
 * Build:  gcc -Wall -Wextra -O2 -pthread -o library library.c
 * Run:    ./library          (real timings, ~46 s)
 *         ./library --fast   (same logic, all delays divided by 10)
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CAPACITY            5      /* size of the shared reservation queue */
#define TOTAL_RESERVATIONS 15      /* number of reservations to submit     */
#define PRODUCE_DELAY_MS 1000      /* student: one submission per second   */
#define PROCESS_DELAY_MS 3000      /* staff: three seconds per reservation */
#define MONITOR_DELAY_MS 4000      /* monitor: report every four seconds   */

/* Abort with a clear message if a pthread call fails (they return an errno
 * value instead of setting errno). */
#define PT_CHECK(call)                                                     \
    do {                                                                   \
        int rc_ = (call);                                                  \
        if (rc_ != 0) {                                                    \
            fprintf(stderr, "FATAL %s:%d: %s failed: %s\n", __FILE__,     \
                    __LINE__, #call, strerror(rc_));                       \
            exit(EXIT_FAILURE);                                            \
        }                                                                  \
    } while (0)

typedef struct {
    int reservation_id;     /* 1..15, assigned by the producer       */
    int book_id;            /* 1..20, even = available, odd = not    */
    int student_id;         /* who asked for the book                */
} Reservation;

/* All state shared between the three threads lives in this structure and
 * is ONLY read or written while holding lib.lock. */
typedef struct {
    Reservation     queue[CAPACITY];
    int             head;           /* index of the oldest element  */
    int             tail;           /* index of the next free slot  */
    int             count;          /* number of queued elements    */

    int             submitted;
    int             processed;
    int             approved;
    int             rejected;
    int             producer_done;  /* producer has submitted all 15 */
    int             all_done;       /* consumer has processed all 15 */

    pthread_mutex_t lock;
    pthread_cond_t  not_full;
    pthread_cond_t  not_empty;
    pthread_cond_t  finished;
} Library;

static Library          lib;
static pthread_mutex_t  log_lock = PTHREAD_MUTEX_INITIALIZER;
static struct timespec  t_start;
static int              g_scale = 1;   /* --fast divides delays by 10 */

/* ------------------------------------------------------------------ */
/* Utilities                                                            */
/* ------------------------------------------------------------------ */

static double elapsed_s(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)(now.tv_sec - t_start.tv_sec) +
           (double)(now.tv_nsec - t_start.tv_nsec) / 1e9;
}

/* Thread-safe logger: one whole line is printed under log_lock, so lines
 * from different threads never interleave. Prefix = elapsed time + role. */
static void log_msg(const char *role, const char *fmt, ...)
{
    va_list ap;
    PT_CHECK(pthread_mutex_lock(&log_lock));
    printf("[t=+%5.1fs][%-8s] ", elapsed_s() * g_scale, role);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
    PT_CHECK(pthread_mutex_unlock(&log_lock));
}

/* Sleep for ms milliseconds (scaled), restarting if interrupted. */
static void sleep_ms(long ms)
{
    ms /= (g_scale == 1 ? 1 : 10);
    struct timespec req = { ms / 1000, (ms % 1000) * 1000000L };
    while (nanosleep(&req, &req) == -1 && errno == EINTR)
        ;
}

/* Deterministic book id for a reservation: mix of even and odd ids. */
static int book_for(int reservation_id)
{
    return (reservation_id * 7 + 3) % 20 + 1;
}

/* ------------------------------------------------------------------ */
/* Queue operations - caller MUST hold lib.lock                         */
/* ------------------------------------------------------------------ */

static void queue_init(Library *l)
{
    pthread_condattr_t ca;

    memset(l->queue, 0, sizeof l->queue);
    l->head = l->tail = l->count = 0;
    l->submitted = l->processed = l->approved = l->rejected = 0;
    l->producer_done = l->all_done = 0;

    PT_CHECK(pthread_mutex_init(&l->lock, NULL));
    PT_CHECK(pthread_cond_init(&l->not_full, NULL));
    PT_CHECK(pthread_cond_init(&l->not_empty, NULL));
    /* The monitor's timed wait uses an absolute CLOCK_MONOTONIC deadline,
     * so it is unaffected by wall-clock changes. */
    PT_CHECK(pthread_condattr_init(&ca));
    PT_CHECK(pthread_condattr_setclock(&ca, CLOCK_MONOTONIC));
    PT_CHECK(pthread_cond_init(&l->finished, &ca));
    PT_CHECK(pthread_condattr_destroy(&ca));
}

static void queue_destroy(Library *l)
{
    PT_CHECK(pthread_cond_destroy(&l->finished));
    PT_CHECK(pthread_cond_destroy(&l->not_empty));
    PT_CHECK(pthread_cond_destroy(&l->not_full));
    PT_CHECK(pthread_mutex_destroy(&l->lock));
}

/* Insert at the tail of the circular buffer. Precondition: count < CAPACITY */
static void queue_push(Library *l, Reservation r)
{
    l->queue[l->tail] = r;
    l->tail = (l->tail + 1) % CAPACITY;     /* wrap around */
    l->count++;
}

/* Remove from the head of the circular buffer. Precondition: count > 0 */
static Reservation queue_pop(Library *l)
{
    Reservation r = l->queue[l->head];
    l->head = (l->head + 1) % CAPACITY;     /* wrap around */
    l->count--;
    return r;
}

/* ------------------------------------------------------------------ */
/* Threads                                                              */
/* ------------------------------------------------------------------ */

/* PRODUCER: student submitting 15 reservations, one per second. */
static void *producer(void *arg)
{
    (void)arg;
    for (int id = 1; id <= TOTAL_RESERVATIONS; id++) {
        /* Simulated "time to fill in the form" happens OUTSIDE the lock,
         * so the consumer and monitor are never blocked by our sleep. */
        sleep_ms(PRODUCE_DELAY_MS);

        Reservation r = { .reservation_id = id, .book_id = book_for(id),
                          .student_id = 2026000 + id };

        PT_CHECK(pthread_mutex_lock(&lib.lock));
        /* FULL handling: wait until the consumer frees a slot.
         * A while-loop (not an if) is required: pthread_cond_wait may wake
         * up spuriously, and the condition must be re-checked after we
         * re-acquire the mutex. pthread_cond_wait atomically releases the
         * mutex while sleeping and re-locks it before returning. */
        if (lib.count == CAPACITY) {
            log_msg("PRODUCER", "queue FULL (%d/%d) - student waiting to submit #%d",
                    lib.count, CAPACITY, id);
            while (lib.count == CAPACITY)
                PT_CHECK(pthread_cond_wait(&lib.not_full, &lib.lock));
            log_msg("PRODUCER", "space available (%d/%d) - student resumes", lib.count,
                    CAPACITY);
        }
        queue_push(&lib, r);
        lib.submitted++;
        log_msg("PRODUCER", "submitted reservation #%-2d (book %2d)   queue %d/%d",
                r.reservation_id, r.book_id, lib.count, CAPACITY);
        /* Wake the consumer if it is waiting for work. */
        PT_CHECK(pthread_cond_signal(&lib.not_empty));
        PT_CHECK(pthread_mutex_unlock(&lib.lock));
    }

    PT_CHECK(pthread_mutex_lock(&lib.lock));
    lib.producer_done = 1;
    /* Broadcast so a consumer waiting on an empty queue can see that no more
     * work will ever arrive. */
    PT_CHECK(pthread_cond_broadcast(&lib.not_empty));
    PT_CHECK(pthread_mutex_unlock(&lib.lock));
    log_msg("PRODUCER", "all %d reservations submitted - producer exits", TOTAL_RESERVATIONS);
    return NULL;
}

/* CONSUMER: library staff processing reservations (3 s each). */
static void *consumer(void *arg)
{
    (void)arg;
    for (;;) {
        PT_CHECK(pthread_mutex_lock(&lib.lock));
        /* EMPTY handling: wait while there is nothing to process and the
         * producer may still submit more. while-loop for spurious wakeups. */
        if (lib.count == 0 && !lib.producer_done)
            log_msg("STAFF", "queue EMPTY - staff waiting for reservations");
        while (lib.count == 0 && !lib.producer_done)
            PT_CHECK(pthread_cond_wait(&lib.not_empty, &lib.lock));

        if (lib.count == 0 && lib.producer_done) {     /* no more work ever */
            PT_CHECK(pthread_mutex_unlock(&lib.lock));
            break;
        }
        Reservation r = queue_pop(&lib);
        log_msg("STAFF", "took reservation #%-2d (book %2d)      queue %d/%d",
                r.reservation_id, r.book_id, lib.count, CAPACITY);
        /* A slot is now free: wake the producer if it is blocked on FULL. */
        PT_CHECK(pthread_cond_signal(&lib.not_full));
        PT_CHECK(pthread_mutex_unlock(&lib.lock));

        /* Processing is done WITHOUT the lock held - the producer can keep
         * filling the queue and the monitor can keep reading meanwhile. */
        sleep_ms(PROCESS_DELAY_MS);
        int approved = (r.book_id % 2 == 0);   /* even id = book available */

        PT_CHECK(pthread_mutex_lock(&lib.lock));
        lib.processed++;
        if (approved)
            lib.approved++;
        else
            lib.rejected++;
        log_msg("STAFF", "reservation #%-2d (book %2d) %s   [processed %d/%d]",
                r.reservation_id, r.book_id, approved ? "APPROVED" : "REJECTED",
                lib.processed, TOTAL_RESERVATIONS);
        int finished = (lib.processed == TOTAL_RESERVATIONS);
        if (finished) {
            /* Safe termination: set the flag under the lock, then wake
             * EVERY waiter on EVERY condition so no thread stays blocked. */
            lib.all_done = 1;
            PT_CHECK(pthread_cond_broadcast(&lib.finished));
            PT_CHECK(pthread_cond_broadcast(&lib.not_full));
            PT_CHECK(pthread_cond_broadcast(&lib.not_empty));
        }
        PT_CHECK(pthread_mutex_unlock(&lib.lock));
        if (finished)
            break;
    }
    log_msg("STAFF", "all reservations processed - staff exits");
    return NULL;
}

/* MONITOR: every 4 s take a consistent snapshot of the statistics. */
static void *monitor(void *arg)
{
    (void)arg;
    struct timespec deadline;
    clock_gettime(CLOCK_MONOTONIC, &deadline);

    PT_CHECK(pthread_mutex_lock(&lib.lock));
    while (!lib.all_done) {
        /* Absolute deadline = previous deadline + 4 s (no drift). */
        long step_ms = MONITOR_DELAY_MS / (g_scale == 1 ? 1 : 10);
        deadline.tv_sec  += step_ms / 1000;
        deadline.tv_nsec += (step_ms % 1000) * 1000000L;
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000L;
        }
        /* Timed wait releases the lock while sleeping. It returns early only
         * if 'finished' is broadcast, so the monitor never lingers. */
        int rc = 0;
        while (!lib.all_done && rc != ETIMEDOUT) {
            rc = pthread_cond_timedwait(&lib.finished, &lib.lock, &deadline);
            if (rc != 0 && rc != ETIMEDOUT)
                PT_CHECK(rc);
        }
        if (lib.all_done)
            break;
        /* We hold the lock here, so all five values come from the same
         * instant - a consistent snapshot. */
        log_msg("MONITOR", "submitted=%-2d processed=%-2d approved=%-2d rejected=%-2d queue=%d/%d",
                lib.submitted, lib.processed, lib.approved, lib.rejected, lib.count, CAPACITY);
    }
    log_msg("MONITOR", "FINAL  submitted=%-2d processed=%-2d approved=%-2d rejected=%-2d queue=%d/%d",
            lib.submitted, lib.processed, lib.approved, lib.rejected, lib.count, CAPACITY);
    PT_CHECK(pthread_mutex_unlock(&lib.lock));
    log_msg("MONITOR", "work complete - monitor exits");
    return NULL;
}

/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    pthread_t t_prod, t_cons, t_mon;

    if (argc > 1 && strcmp(argv[1], "--fast") == 0)
        g_scale = 10;
    else if (argc > 1) {
        fprintf(stderr, "usage: %s [--fast]\n", argv[0]);
        return EXIT_FAILURE;
    }
    clock_gettime(CLOCK_MONOTONIC, &t_start);
    setvbuf(stdout, NULL, _IOLBF, 0);

    printf("Library Book Reservation System\n");
    printf("queue capacity=%d, reservations=%d, submit every %ds, process %ds, monitor every %ds%s\n\n",
           CAPACITY, TOTAL_RESERVATIONS, PRODUCE_DELAY_MS / 1000, PROCESS_DELAY_MS / 1000,
           MONITOR_DELAY_MS / 1000, g_scale == 1 ? "" : "  (--fast: real time /10, log shows simulated time)");

    queue_init(&lib);
    PT_CHECK(pthread_create(&t_prod, NULL, producer, NULL));
    PT_CHECK(pthread_create(&t_cons, NULL, consumer, NULL));
    PT_CHECK(pthread_create(&t_mon,  NULL, monitor,  NULL));

    PT_CHECK(pthread_join(t_prod, NULL));
    PT_CHECK(pthread_join(t_cons, NULL));
    PT_CHECK(pthread_join(t_mon,  NULL));

    /* All threads have been joined, so reading lib without the lock is safe. */
    int expected_approved = 0;
    for (int id = 1; id <= TOTAL_RESERVATIONS; id++)
        expected_approved += (book_for(id) % 2 == 0);

    printf("\n===== Final Summary =====\n");
    printf("Total submitted : %d\n", lib.submitted);
    printf("Total processed : %d\n", lib.processed);
    printf("Approved        : %d\n", lib.approved);
    printf("Rejected        : %d\n", lib.rejected);
    printf("Queue remaining : %d\n", lib.count);

    int ok = lib.submitted == TOTAL_RESERVATIONS && lib.processed == TOTAL_RESERVATIONS &&
             lib.approved + lib.rejected == lib.processed &&
             lib.approved == expected_approved && lib.count == 0;
    printf("Invariant check : %s (approved + rejected == processed == submitted == %d, "
           "expected approved = %d)\n", ok ? "PASS" : "FAIL", TOTAL_RESERVATIONS,
           expected_approved);

    queue_destroy(&lib);
    PT_CHECK(pthread_mutex_destroy(&log_lock));
    printf("Program terminated successfully\n");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
