/*
 * client.c — TCP chat client (CSC209 Sockets Project).
 *
 * The client keeps one connection to the server. select() watches both that
 * socket and stdin, so a broadcast can be printed while the user is still
 * typing the next line. The socket is non-blocking. Bytes from the server
 * sit in an input buffer until a full line arrives (a read() may return
 * half a line, or several lines). Bytes going out sit in an output buffer
 * until write() accepts them.
 *
 * What you type is forwarded as one protocol line. The server's reply is
 * pretty-printed:
 *
 *   MSG alice hello     ->  alice: hello
 *   JOIN alice          ->  * alice joined
 *   LEAVE alice         ->  * alice left
 *   WHO alice bob       ->  online: alice bob
 *   OK nick set to alice->  nick set to alice
 *   ERR nickname taken  ->  error: nickname taken
 *
 * Usage
 *   ./client <host> <port> [nickname]
 *
 *   ./server 9090
 *   ./client 127.0.0.1 9090 alice
 *
 * Type NICK, WHO, QUIT, or a chat line. Ctrl-D sends QUIT.
 * On teach.cs, use the same high port the server was started with.
 *
 */

#define _POSIX_C_SOURCE 200809L

#include "common.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

/* A server line is "MSG <nick> <text>". <text> can itself be almost IN_SIZE
 * bytes, so the receive buffer has to be larger than the server's input
 * buffer or a long chat line would look truncated. */
#define RECV_SIZE (IN_SIZE + NICK_MAX + 64)

static int sock = -1;              /* the one server connection */
static int interactive = 0;        /* 1 if stdin is a terminal (print a prompt) */
static int stdin_closed = 0;       /* 1 after Ctrl-D */
static int quit_sent = 0;          /* 1 once QUIT has been queued */

static char sock_in[RECV_SIZE];    /* unread server bytes, waiting for '\n' */
static size_t sock_inlen = 0;

static char stdin_in[IN_SIZE];       /* unread typed bytes, waiting for '\n' */
static size_t stdin_inlen = 0;
static int stdin_discard = 0;         /* 1 while throwing away an over-long typed line */

static char outbuf[OUT_SIZE];        /* bytes queued because write() was short */
static size_t outlen = 0;

/* Make fd non-blocking so a slow server cannot stall the keyboard. */
static int set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return -1;
    }
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        return -1;
    }
    return 0;
}

/* Append bytes to the output buffer. Returns 0, or -1 if it cannot fit. */
static int queue_bytes(const char *data, size_t len) {
    if (len > OUT_SIZE || outlen > OUT_SIZE - len) {
        return -1;
    }
    memcpy(outbuf + outlen, data, len);
    outlen += len;
    return 0;
}

/*
 * REPORT: partial writes.
 * write() may send fewer bytes than we asked, or return EAGAIN because the
 * socket is non-blocking and the kernel buffer is full. Leftover bytes stay
 * in outbuf and the select loop waits until the socket is writable again.
 * Returns 0 if the connection is still usable, -1 if it is dead.
 */
static int flush_out(void) {
    while (outlen > 0) {
        ssize_t n = write(sock, outbuf, outlen);
        if (n < 0) {
            if (errno == EINTR) {
                continue;            /* signal, try again */
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return 0;            /* would block; wait for select */
            }
            return -1;               /* EPIPE, ECONNRESET, ... */
        }
        if (n == 0) {
            errno = EPIPE;           /* not a clean short write */
            return -1;
        }
        memmove(outbuf, outbuf + n, outlen - (size_t)n);
        outlen -= (size_t)n;
    }
    return 0;
}

/* Print "> " on a terminal. No-op for a pipe, or after Ctrl-D. */
static void prompt(void) {
    if (!interactive || stdin_closed) {
        return;
    }
    fputs("> ", stdout);            /* no newline, so flush by hand */
    fflush(stdout);
}

/* Print one server line. Returns 1 if the client should exit afterwards. */
static int display_line(const char *line) {
    int stop = 0;

    if (strcmp(line, "OK bye") == 0 || strcmp(line, "ERR server full") == 0) {
        stop = 1;                    /* session is over */
    }

    if (strncmp(line, "MSG ", 4) == 0) {
        const char *rest = line + 4;
        const char *sp = strchr(rest, ' ');
        if (sp != NULL) {
            int nicklen = (int)(sp - rest);
            printf("%.*s: %s\n", nicklen, rest, sp + 1);
        } else {
            printf("%s\n", line);
        }
    } else if (strncmp(line, "JOIN ", 5) == 0) {
        printf("* %s joined\n", line + 5);
    } else if (strncmp(line, "LEAVE ", 6) == 0) {
        printf("* %s left\n", line + 6);
    } else if (strncmp(line, "ERR ", 4) == 0) {
        printf("error: %s\n", line + 4);
    } else if (strncmp(line, "OK ", 3) == 0) {
        /* Drop the OK tag; the rest is already a sentence. */
        printf("%s\n", line + 3);
    } else if (strncmp(line, "WHO", 3) == 0) {
        /* "WHO" or "WHO alice bob". */
        printf("online:%s\n", line + 3);
    } else if (line[0] != '\0') {
        printf("%s\n", line);
    }

    fflush(stdout);                /* a pipe is fully buffered */
    return stop;
}

/*
 * REPORT: partial reads from the server.
 * sock_in holds bytes that are not yet a full line. Returns 0 to keep
 * going, 1 on a clean goodbye, or -1 on a fatal error.
 */
static int extract_server_lines(void) {
    int printed = 0;

    while (1) {
        char *nl;
        size_t linelen;
        size_t consumed;
        int stop;
        int clean_bye;

        nl = memchr(sock_in, '\n', sock_inlen);
        if (nl == NULL) {
            if (sock_inlen >= RECV_SIZE) {
                fprintf(stderr, "server sent a line that is too long\n");
                return -1;                /* no newline, buffer full */
            }
            break;                        /* need more bytes */
        }

        *nl = '\0';
        linelen = (size_t)(nl - sock_in);
        if (linelen > 0 && sock_in[linelen - 1] == '\r') {
            sock_in[linelen - 1] = '\0';        /* strip \r from \r\n */
        }

        /* Decide before memmove; display_line does not keep the pointer. */
        clean_bye = (strcmp(sock_in, "OK bye") == 0);
        stop = display_line(sock_in);
        printed = 1;                        /* include the newline */

        consumed = linelen + 1;
        sock_inlen -= consumed;
        memmove(sock_in, sock_in + consumed, sock_inlen);

        if (stop) {
            /* OK bye is a normal exit. Anything else that stops us is a failure. */
            return clean_bye ? 1 : -1;        /* 1: OK bye, -1: server full */
        }
    }

    if (printed) {
        prompt();
    }
    return 0;
}

/* Returns 0 if the socket is still open, -1 if the server is gone. */
static int read_server(void) {
    ssize_t n;

    if (sock_inlen >= RECV_SIZE) {
        fprintf(stderr, "server sent a line that is too long\n");
        return -1;
    }

    do {
        n = read(sock, sock_in + sock_inlen, RECV_SIZE - sock_inlen);
    } while (n < 0 && errno == EINTR);            /* signal, retry */

    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0;                            /* non-blocking, nothing yet */
        }
        fprintf(stderr, "read: %s\n", strerror(errno));
        return -1;                                /* ECONNRESET, EPIPE, ... */
    }
    if (n == 0) {
        fprintf(stderr, "server closed the connection\n");
        return -1;                                /* orderly close */
    }

    sock_inlen += (size_t)n;
    return extract_server_lines();                /* 0, 1 (bye), or -1 */
}

/* Send one typed line. `line` has no newline. Returns -1 if the socket died. */
static int send_line(const char *line) {
    size_t len = strlen(line);

    if (strcmp(line, "QUIT") == 0) {
        quit_sent = 1;
    }
    if (queue_bytes(line, len) < 0 || queue_bytes("\n", 1) < 0) {
        fprintf(stderr, "outgoing buffer full; disconnecting\n");
        return -1;
    }
    if (flush_out() < 0) {
        fprintf(stderr, "write: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

/*
 * stdin is collected the same way as the socket: a line may arrive in
 * several read() calls (a pipe, or a paste). A line longer than IN_SIZE
 * with no newline is discarded up to the next newline so the following
 * command stays in sync. Empty lines are not sent.
 * Returns 0, or -1 if a send failed.
 */
static int extract_stdin_lines(void) {
    while (1) {
        char *nl;
        size_t linelen;
        size_t consumed;

        nl = memchr(stdin_in, '\n', stdin_inlen);
        if (nl == NULL) {
            if (stdin_inlen >= IN_SIZE) {
                fprintf(stderr, "line too long; discarded\n");
                stdin_inlen = 0;
                stdin_discard = 1;            /* throw away up to next '\n' */
            }
            return 0;                        /* need more bytes */
        }

        *nl = '\0';
        linelen = (size_t)(nl - stdin_in);
        if (linelen > 0 && stdin_in[linelen - 1] == '\r') {
            stdin_in[linelen - 1] = '\0';        /* strip \r from \r\n */
            linelen -= 1;
        }

        consumed = (size_t)(nl - stdin_in) + 1;
        if (stdin_discard) {
            stdin_discard = 0;            /* resync: drop this line */
        } else if (linelen > 0) {
            if (send_line(stdin_in) < 0) {
                stdin_inlen -= consumed;
                memmove(stdin_in, stdin_in + consumed, stdin_inlen);
                return -1;                /* socket died */
            }
        }

        stdin_inlen -= consumed;
        memmove(stdin_in, stdin_in + consumed, stdin_inlen);

        if (linelen == 0 && interactive) {
            prompt();                /* empty line: not sent */
        }
    }
}

/* Append whatever read() returns from stdin, then extract complete lines.
 * read() == 0: EOF (Ctrl-D) -> set stdin_closed, return 0 so the caller
 * sends QUIT. EAGAIN: nothing ready yet -> 0. Other errors -> -1. */
static int read_stdin(void) {
    ssize_t n;

    if (stdin_inlen >= IN_SIZE) {
        /* extract_stdin_lines already decided to discard; keep pulling. */
        stdin_inlen = 0;
    }

    do {
        n = read(STDIN_FILENO, stdin_in + stdin_inlen, IN_SIZE - stdin_inlen);
    } while (n < 0 && errno == EINTR);            /* signal, retry */

    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0;
        }
        fprintf(stderr, "stdin: %s\n", strerror(errno));
        return -1;
    }
    if (n == 0) {
        stdin_closed = 1;                    /* Ctrl-D: caller sends QUIT */
        return 0;
    }

    stdin_inlen += (size_t)n;
    return extract_stdin_lines();
}

/*
 * REPORT: connect.
 * getaddrinfo resolves a hostname (localhost, a teach.cs machine name) or
 * a dotted IPv4 address. We try each returned address until one connect()
 * succeeds. Connection refused, no route, and an unknown host are reported
 * and the program exits; there is no server to talk to.
 */
static int connect_to(const char *host, int port) {
    char portstr[8];
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    struct addrinfo *rp;
    int fd = -1;
    int saved_errno = 0;
    int rc;

    snprintf(portstr, sizeof(portstr), "%d", port);

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    rc = getaddrinfo(host, portstr, &hints, &res);
    if (rc != 0) {
        fprintf(stderr, "getaddrinfo %s: %s\n", host, gai_strerror(rc));
        return -1;                /* unknown host */
    }

    for (rp = res; rp != NULL; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) {
            saved_errno = errno;
            continue;
        }
        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) {
            break;                /* connected */
        }
        saved_errno = errno;        /* close() may clobber errno */
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);

    if (fd < 0) {
        if (saved_errno == 0) {
            saved_errno = errno;
        }
        fprintf(stderr, "connect %s:%d: %s\n", host, port, strerror(saved_errno));
        return -1;                   /* refused, no route, ... */
    }
    if (fd >= FD_SETSIZE || set_nonblocking(fd) < 0) {
        fprintf(stderr, "cannot watch socket: %s\n", strerror(errno));
        close(fd);                /* select() cannot watch it */
        return -1;
    }
    return fd;
}

static int parse_port(const char *s) {
    char *end = NULL;
    long v;

    errno = 0;
    v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < 1 || v > 65535) {
        return -1;
    }
    return (int)v;
}

static void usage(const char *argv0) {
    fprintf(stderr, "usage: %s <host> <port> [nickname]\n", argv0);
}

int main(int argc, char **argv) {
    const char *host;
    const char *nick = NULL;
    int port;
    int done = 0;
    int status = 0;

    if (argc != 3 && argc != 4) {
        usage(argv[0]);
        return 1;
    }
    host = argv[1];
    port = parse_port(argv[2]);
    if (port < 0) {
        usage(argv[0]);
        return 1;
    }
    if (argc == 4) {
        nick = argv[3];
        if (nick[0] == '\0' || strlen(nick) > NICK_MAX) {
            fprintf(stderr, "nickname must be 1 to %d characters\n", NICK_MAX);
            return 1;
        }
    }

    /* A write after the server has gone must not kill us with SIGPIPE. */
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);
    interactive = isatty(STDIN_FILENO);

    sock = connect_to(host, port);
    if (sock < 0) {
        return 1;
    }

    if (nick != NULL) {
        char line[NICK_MAX + 8];
        snprintf(line, sizeof(line), "NICK %s", nick);
        if (send_line(line) < 0) {
            close(sock);
            return 1;
        }
    }

    /*
     * REPORT: select loop.
     * The socket is in the read set for server messages. stdin is in the
     * read set until the user closes it (Ctrl-D). The socket is in the
     * write set only while outbuf still holds bytes, which is what lets a
     * short write finish later without blocking the next read.
     */
    while (!done) {
        fd_set readfds;
        fd_set writefds;
        int maxfd = sock;
        int ready;

        FD_ZERO(&readfds);
        FD_ZERO(&writefds);
        FD_SET(sock, &readfds);
        if (!stdin_closed) {
            FD_SET(STDIN_FILENO, &readfds);
        }
        if (outlen > 0) {
            FD_SET(sock, &writefds);
        }

        ready = select(maxfd + 1, &readfds, &writefds, NULL, NULL);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("select");
            status = 1;
            done = 1;
            break;
        }

        if (outlen > 0 && FD_ISSET(sock, &writefds)) {
            if (flush_out() < 0) {
                fprintf(stderr, "write: %s\n", strerror(errno));
                status = 1;
                done = 1;
                break;
            }
        }

        if (FD_ISSET(sock, &readfds)) {
            int rc = read_server();
            if (rc != 0) {
                /* 1 is a clean "OK bye". -1 is a dropped connection. */
                if (rc < 0) {
                    status = 1;
                }
                done = 1;
                break;
            }
        }

        if (!stdin_closed && FD_ISSET(STDIN_FILENO, &readfds)) {
            if (read_stdin() < 0) {
                status = 1;
                done = 1;
                break;
            }
        }

        /* Ctrl-D: tell the server we are leaving, then wait for OK bye
         * or for the server to close. Do not block forever if the send
         * already failed. */
        if (stdin_closed && !quit_sent) {
            if (send_line("QUIT") < 0) {
                status = 1;
                done = 1;
            }
        }
    }

    if (sock >= 0) {
        close(sock);
    }
    return status;
}















