# A Simple TCP Chat Room Application in C


### Contributors
* [Rohan Kuan](https://github.com/rohanuoft)
* [Justin Yoon](https://github.com/justinyoon95)

A small TCP chat server and client for the CSC209 sockets project.

One server holds up to 20 people in a single room. Anything one person says is sent to everyone else, including themselves. The server is one process. It watches every connection at the same time with `select()`, so a slow client cannot freeze the room.

## What is in this directory

| File | What it is |
|---|---|
| `server.c` | The chat server |
| `client.c` | The chat client |
| `common.h` | Shared limits (port, nickname length, buffer sizes) |
| `Makefile` | Builds both programs with separate compilation |

## Build

On teach.cs, from this directory:

```bash
make
```

That compiles `server.c` to `server.o`, `client.c` to `client.o`, then links them into `server` and `client`.

Other useful commands:

```bash
make server     # only the server
make client     # only the client
make clean      # delete the binaries and .o files, not the source
```

The flags are `-std=c99 -Wall -Wextra -Wpedantic -g`. A warning-free build here is a warning-free build on teach.cs. Warnings cost 10%.

## Run it

Pick a high port nobody else on the machine is using. `9090` is the default if you leave the port off the server command. On a shared machine, pick something else, for example `45123`.

Terminal 1, the server:

```bash
./server 45123
```

You should see:

```text
[server] listening on port 45123
```

Leave that terminal running. Server messages go to stderr, so they stay visible while chat happens on the clients.

Terminal 2, 3, and 4, one client each:

```bash
./client 127.0.0.1 45123 alice
./client 127.0.0.1 45123 bob
./client 127.0.0.1 45123 carol
```

`127.0.0.1` means "this machine". `localhost` works too. To reach a server on another teach.cs machine, use that machine's name instead of `127.0.0.1`.

The nickname is optional. Without it, connect and type the nick yourself:

```bash
./client 127.0.0.1 45123
```

Then, at the `>` prompt:

```text
NICK alice
```

Stop the server with Ctrl-C in its terminal.

## What you type

Commands are the first word of the line, and they are case-sensitive. `nick` is not `NICK`.

| You type | What happens |
|---|---|
| `NICK alice` | Join the room, or change your name |
| `hello` | Chat. Same as `MSG hello` |
| `MSG hello there` | Chat, including spaces |
| `WHO` | Ask who is in the room |
| `QUIT` | Leave |
| Ctrl-D | Same as `QUIT` |

You must `NICK` before you can chat or ask `WHO`.

A nickname is 1 to 31 characters. It must start with a letter. After that it may contain letters, digits, `_`, or `-`. `Alice` and `alice` are different names.

`WHO` by itself is the command. To say the word "WHO" in chat, type `MSG WHO`.

## What you see

The client prints the server's lines in a shorter form. On a terminal it also prints `>` when it is your turn to type. Your own chat line comes back to you, because the server sends every message to the whole room.

| On the wire | On your screen |
|---|---|
| `MSG alice hello` | `alice: hello` |
| `JOIN bob` | `* bob joined` |
| `LEAVE bob` | `* bob left` |
| `WHO alice bob` | `online: alice bob` |
| `ERR nickname taken` | `error: nickname taken` |
| `OK nick set to alice` | `nick set to alice` |

A first join also receives a `JOIN` line for everyone already in the room, so the new person sees who is there.

Changing a nickname looks like the old name left and the new name joined.

## A short demo

1. Start the server on a free port.
2. Start three clients: `alice`, `bob`, and `carol`.
3. From alice, type `hello everyone`. Bob and carol should both print `alice: hello everyone`. Alice sees it too.
4. From bob, type `WHO`. Bob's screen should list `alice`, `bob`, and `carol`.
5. From carol, type `NICK alice`. Carol should see `error: nickname taken`.
6. From carol, type `QUIT`. Alice and bob should see `* carol left`. Carol's client exits.

You can also talk to the server with `nc` if you want to see the raw lines:

```bash
nc 127.0.0.1 45123
```

Type `NICK dave` and press Enter. The reply is `OK nick set to dave`.

## When something goes wrong

| What you did | What you get |
|---|---|
| Chat or `WHO` before `NICK` | `error: send NICK <name> first` |
| Bad nickname (`1abc`, empty, too long, spaces) | `error: invalid nickname` |
| Name already in the room | `error: nickname taken` |
| Empty chat line | `error: empty message` |
| A 21st client connects | `error: server full`, then that client exits. The other 20 stay up. |
| Server is not running | `connect ...: Connection refused` |
| Bad port (`0`, `abc`, `99999`) | A usage line, exit code 1 |
| Ctrl-C on the server | Every client sees `server closed the connection` |

The server also writes a line to stderr when someone connects, picks a nick, is dropped, or is refused because the room is full.

## How it stays responsive

Neither program blocks on one person.

- The server keeps a fixed table of 20 clients. It does not call `malloc` when someone connects.
- Every socket is non-blocking. `select()` waits until a socket is readable or writable.
- Input is collected until a newline, so a line split across several `read()` calls is still one message.
- Output sits in a buffer when `write()` cannot send it all. A client who falls too far behind is disconnected so they cannot stall the others.
- A full room is refused with `ERR server full` and that one connection is closed. Everyone already inside is left alone.

The limits live in `common.h`:

| Name | Value | Meaning |
|---|---|---|
| `DEFAULT_PORT` | 9090 | Port if you start `./server` with no argument |
| `MAX_CLIENTS` | 20 | Seats in the room |
| `NICK_MAX` | 31 | Longest nickname, not counting the ending `\0` |
| `IN_SIZE` | 2048 | Unread input kept per client |
| `OUT_SIZE` | 16384 | Unsent output kept per client |

## Protocol, briefly

Every message is one line of text ending in `\n`. The first word is the type.

Client to server: `NICK`, `MSG`, `WHO`, `QUIT`, or a bare chat line after `NICK`.

Server to client: `OK`, `ERR`, `JOIN`, `LEAVE`, `MSG`, `WHO`.

The full layout, including what each error means, is at the top of `server.c` and in the Communication Protocol section of the report. That section is what gets marked. This README is only so a person can build and run the programs.

## Academic integrity

`server.c`, `client.c`, and the `Makefile` were written with assistance from Grok (xAI), November 2026. That citation is in each of those files. Every group member must be able to explain every part of the code.
