#ifndef COMMON_H
#define COMMON_H

/*
 * Shared limits for the broadcast chat room.
 * server.c and client.c both include this header.
 *
 * On teach.cs, pick a port nobody else is using (the server takes the
 * port from argv, and falls back to DEFAULT_PORT).
 */

#define DEFAULT_PORT 9090

/* Concurrent clients the server will hold at once. The assignment
 * requires at least three overlapping connections; the extra slots
 * are so a fourth client can be rejected cleanly instead of crashing. */
#define MAX_CLIENTS 20

/* Nickname length, not counting the terminating NUL. */
#define NICK_MAX 31

/* Bytes of unread input stored per client. A line longer than this
 * with no newline is treated as an error and the client is dropped. */
#define IN_SIZE 2048

/* Bytes of pending output stored per client. A client that falls this
 * far behind is disconnected so it cannot stall the others. */
#define OUT_SIZE 16384

#endif
