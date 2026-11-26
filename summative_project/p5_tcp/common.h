/*
 * common.h - shared helpers for the event registration server and client.
 *
 * Wire protocol (text, one command / response per line, terminated by '\n';
 * a trailing '\r' is tolerated):
 *
 *   server -> client on connect   OK WELCOME <banner>
 *   AUTH <student_id>             OK AUTH <id> <message>
 *                                 ERR AUTH_FAILED <message>
 *   LIST                          OK EVENTS <n>
 *                                 EVENT <id>|<name>|<capacity>|<registered>|<available>
 *                                 ... (n lines) ...
 *                                 END
 *   REGISTER <event_id>           OK REGISTERED <id> <message>
 *                                 ERR DUPLICATE | ERR FULL | ERR NO_SUCH_EVENT | ERR BAD_REQUEST
 *   MYEVENTS                      OK MYEVENTS <comma separated ids or ->
 *   QUIT                          OK BYE <id>
 *   (before AUTH)                 ERR NOT_AUTHENTICATED <message>
 *   (anything else)               ERR UNKNOWN_COMMAND <message>
 */
#ifndef COMMON_H
#define COMMON_H

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>

#define MAX_LINE 512            /* longest accepted protocol line          */

/* Per-connection receive buffer: TCP is a byte stream, so one recv() may
 * return half a line or several lines. We buffer and split on '\n'. */
typedef struct {
    int    fd;
    char   buf[MAX_LINE * 2];
    size_t len;                 /* bytes currently held in buf             */
} LineReader;

static inline void lr_init(LineReader *lr, int fd)
{
    lr->fd  = fd;
    lr->len = 0;
}

/*
 * read_line: copy the next complete line (without "\r\n") into out.
 * Returns  >= 0  length of the line
 *          -1    peer closed the connection (recv returned 0) or error
 *          -2    receive timeout (SO_RCVTIMEO expired)
 *          -3    line longer than MAX_LINE (protocol violation)
 */
static inline ssize_t read_line(LineReader *lr, char *out, size_t outsz)
{
    for (;;) {
        /* 1. Is there already a full line in the buffer? */
        char *nl = memchr(lr->buf, '\n', lr->len);
        if (nl != NULL) {
            size_t n = (size_t)(nl - lr->buf);          /* line length   */
            size_t take = n;
            if (take > 0 && lr->buf[take - 1] == '\r')
                take--;                                  /* strip \r      */
            if (take >= outsz)
                return -3;
            memcpy(out, lr->buf, take);
            out[take] = '\0';
            /* shift the remaining bytes to the front of the buffer */
            memmove(lr->buf, nl + 1, lr->len - n - 1);
            lr->len -= n + 1;
            return (ssize_t)take;
        }
        if (lr->len >= MAX_LINE)
            return -3;                                   /* no \n in sight */

        /* 2. Need more bytes from the socket. */
        ssize_t r = recv(lr->fd, lr->buf + lr->len, sizeof lr->buf - lr->len, 0);
        if (r == 0)
            return -1;                                   /* orderly close */
        if (r < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return -2;                               /* idle timeout  */
            return -1;                                   /* reset, etc.   */
        }
        lr->len += (size_t)r;
    }
}

/* send_all: send() may write fewer bytes than asked; loop until done.
 * MSG_NOSIGNAL: a write to a closed peer returns EPIPE instead of killing
 * the whole process with SIGPIPE. Returns 0 on success, -1 on error. */
static inline int send_all(int fd, const char *data, size_t len)
{
    while (len > 0) {
        ssize_t w = send(fd, data, len, MSG_NOSIGNAL);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        data += w;
        len  -= (size_t)w;
    }
    return 0;
}

static inline int send_str(int fd, const char *s)
{
    return send_all(fd, s, strlen(s));
}

#endif
