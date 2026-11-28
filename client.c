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

static char stdin_in[IN_SIZE];
static size_t stdin_inlen = 0;
static int stdin_discard = 0; /* 1 while throwing away an over-long typed line */

static char outbuf[OUT_SIZE];
static size_t outlen = 0;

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

































