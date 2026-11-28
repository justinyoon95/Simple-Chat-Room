# CSC209 Sockets Project — Broadcast Chat Room
#
# One command builds everything:
#
#   make              compile server and client
#   make server       compile only the server
#   make client       compile only the client
#   make clean        delete binaries and object files (not the .c files)
#
# Separate compilation, which the handout requires:
#
#   server.c  --gcc -c-->  server.o  --gcc-->  server
#   client.c  --gcc -c-->  client.o  --gcc-->  client
#
# A change to server.c rebuilds server.o and relinks server. client.o is
# left alone. A change to common.h rebuilds both object files, because
# both .c files include that header.
#
# Recipe lines (the indented commands under a target) must start with a
# real tab character, not spaces. Make will refuse the file otherwise.
#
# Academic integrity
# ------------------
# Written with assistance from Grok (xAI), November 2026.

# ---------------------------------------------------------------------------
# Compiler and flags
# ---------------------------------------------------------------------------

# C compiler on teach.cs. Override from the shell with: make CC=clang
CC = gcc

# -std=c99    the C dialect used in this course
# -Wall       common warnings
# -Wextra     additional warnings
# -Wpedantic  non-standard constructs
# -g          debug symbols for gdb
#
# Warnings on teach.cs cost 10%. Do not add -w, and do not submit code
# that prints a warning under these flags.
CFLAGS = -std=c99 -Wall -Wextra -Wpedantic -g

# Extra libraries to link. POSIX sockets (socket, bind, listen, accept,
# connect, select) are in libc on teach.cs, so this stays empty.
# If a later machine needs libsocket, this is the one line to change:
#   LDLIBS = -lsocket
LDLIBS =

# ---------------------------------------------------------------------------
# Source layout
#
#   common.h   shared constants (port, buffer sizes, max clients)
#   server.c   listening socket, select loop, client table, broadcast
#   client.c   connect, stdin and socket select loop
#
# To split a program later, add the new file to the matching _SRCS list:
#
#   SERVER_SRCS = server.c server_net.c
#
# The %.o rule below compiles each new .c file on its own. No other rule
# has to change.
# ---------------------------------------------------------------------------

SERVER_SRCS = server.c
CLIENT_SRCS = client.c

# Object files: the same names as the sources, with .c replaced by .o.
# $(SERVER_SRCS:.c=.o) is a substitution reference. server.c becomes server.o.
SERVER_OBJS = $(SERVER_SRCS:.c=.o)
CLIENT_OBJS = $(CLIENT_SRCS:.c=.o)

# Both programs include common.h. Listing it here makes every .o depend
# on it, so editing the header forces a rebuild of both.
HEADERS = common.h

# Executable names. `make`, `make server`, and `make client` use these.
SERVER_BIN = server
CLIENT_BIN = client

# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------

# all is the default because it is the first target in the file.
# `make` with no arguments is the same as `make all`.
# .PHONY marks a target that is not a real file. Without it, a file named
# "all" in this directory would stop Make from building anything.
.PHONY: all
all: $(SERVER_BIN) $(CLIENT_BIN)

# Link the server. Make runs this only after every file in $(SERVER_OBJS)
# is up to date. The %.o rule below is what produces those object files.
#
# $@  the target (server)
# $^  every prerequisite (server.o, and any later server objects)
$(SERVER_BIN): $(SERVER_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

# Link the client. Same pattern as the server, different objects.
$(CLIENT_BIN): $(CLIENT_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

# Compile one .c file to one .o file. "%" matches the file name stem, so
# this one rule covers server.c and client.c (and any file added later).
#
# $<  the first prerequisite, the .c file
# $@  the target, the .o file
#
# -c means "compile only, do not link". That is the separate-compilation
# step. The link happens in the server and client rules above.
%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) -c -o $@ $<

# If a recipe fails halfway through, delete the file it was writing.
# Otherwise a later `make` can see a half-written .o, decide it is newer
# than the .c file, and never rebuild it.
.DELETE_ON_ERROR:

# Remove everything `make` generated. Source files are not listed here,
# so they cannot be deleted by `make clean`.
.PHONY: clean
clean:
	rm -f $(SERVER_OBJS) $(CLIENT_OBJS) $(SERVER_BIN) $(CLIENT_BIN)
