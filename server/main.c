/* Signalscope server: TCP join and player list (SIG-6).
 *
 * One thread. poll() watches the listening socket and every client
 * socket. Each client sends lines; each full line is handled in
 * handle_line().
 *
 * Usage: signalscope-server [port]
 */
#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "players.h"
#include "protocol.h"

#define DEFAULT_PORT 5137

/* More connections than player slots, so a 9th client can connect and
 * be told the game is full. */
#define MAX_CLIENTS 16

struct client {
    int fd;          /* -1 when the slot is free */
    int player_id;   /* 0 until the client has joined */
    char buf[PROTOCOL_LINE_MAX + 1];
    size_t len;
    int discarding;  /* 1 while skipping the rest of a too-long line */
};

static struct client clients[MAX_CLIENTS];

/* Send all of data, or give up quietly if the socket is broken.
 * A broken socket is noticed and closed on the next poll(). */
static void send_all(int fd, const char *data, size_t len)
{
    while (len > 0) {
        ssize_t n = send(fd, data, len, 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return;
        data += n;
        len -= (size_t)n;
    }
}

static void send_error(struct client *c, enum error_code code)
{
    char out[PROTOCOL_OUT_MAX];
    size_t len = protocol_format_error(out, sizeof(out), code);
    send_all(c->fd, out, len);
}

static void broadcast_players(void)
{
    struct player list[MAX_PLAYERS];
    int count = players_list(list);

    char out[PROTOCOL_OUT_MAX];
    size_t len = protocol_format_players(out, sizeof(out), list, count);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd >= 0)
            send_all(clients[i].fd, out, len);
    }
}

static void handle_join(struct client *c, const struct client_msg *msg)
{
    if (c->player_id != 0) {
        send_error(c, ERR_ALREADY_JOINED);
        return;
    }

    int id = 0;
    switch (players_add(msg->name, msg->role, &id)) {
    case JOIN_FULL:
        send_error(c, ERR_GAME_FULL);
        return;
    case JOIN_HUNTER_TAKEN:
        send_error(c, ERR_HUNTER_TAKEN);
        return;
    case JOIN_OK:
        break;
    }

    c->player_id = id;

    char out[PROTOCOL_OUT_MAX];
    size_t len = protocol_format_joined(out, sizeof(out), id);
    send_all(c->fd, out, len);

    broadcast_players();
    printf("player %d joined as %s\n", id, msg->name);
}

static void handle_line(struct client *c, const char *line)
{
    struct client_msg msg = protocol_parse(line);

    switch (msg.type) {
    case MSG_JOIN:
        handle_join(c, &msg);
        break;
    case MSG_INVALID:
        send_error(c, ERR_INVALID_MESSAGE);
        break;
    }
}

static void close_client(struct client *c)
{
    printf("connection %d closed\n", c->fd);
    close(c->fd);
    /* SIG-18: remove the player from the table and send the new list.
     * Until then a player who quits stays listed. */
    c->fd = -1;
    c->player_id = 0;
    c->len = 0;
    c->discarding = 0;
}

/* Read what the client sent and handle every complete line in it.
 * Returns 0 if the connection should be closed. */
static int read_client(struct client *c)
{
    char chunk[512];
    ssize_t n = recv(c->fd, chunk, sizeof(chunk), 0);
    if (n < 0 && errno == EINTR)
        return 1;
    if (n <= 0)
        return 0;

    for (ssize_t i = 0; i < n; i++) {
        char ch = chunk[i];

        if (ch == '\n') {
            if (c->discarding)
                send_error(c, ERR_LINE_TOO_LONG);
            else {
                c->buf[c->len] = '\0';
                handle_line(c, c->buf);
            }
            c->len = 0;
            c->discarding = 0;
        } else if (c->discarding) {
            continue;
        } else if (c->len < PROTOCOL_LINE_MAX) {
            c->buf[c->len++] = ch;
        } else {
            c->discarding = 1;
        }
    }
    return 1;
}

static void accept_client(int listen_fd)
{
    int fd = accept(listen_fd, NULL, NULL);
    if (fd < 0)
        return;

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd < 0) {
            clients[i].fd = fd;
            clients[i].player_id = 0;
            clients[i].len = 0;
            clients[i].discarding = 0;
            printf("connection %d opened\n", fd);
            return;
        }
    }

    /* No free connection slot. */
    close(fd);
}

static int open_listener(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return -1;
    }
    if (listen(fd, 8) < 0) {
        perror("listen");
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char **argv)
{
    int port = DEFAULT_PORT;
    if (argc > 1) {
        char *end = NULL;
        long p = strtol(argv[1], &end, 10);
        if (*argv[1] == '\0' || *end != '\0' || p < 1 || p > 65535) {
            fprintf(stderr, "usage: %s [port]\n", argv[0]);
            return 1;
        }
        port = (int)p;
    }

    /* Writing to a client that already hung up would otherwise kill
     * the whole server. */
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);

    for (int i = 0; i < MAX_CLIENTS; i++)
        clients[i].fd = -1;

    int listen_fd = open_listener(port);
    if (listen_fd < 0)
        return 1;
    printf("listening on TCP port %d\n", port);

    for (;;) {
        /* Slot 0 is the listener; slot i + 1 is clients[i]. */
        struct pollfd fds[MAX_CLIENTS + 1];
        fds[0].fd = listen_fd;
        fds[0].events = POLLIN;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            fds[i + 1].fd = clients[i].fd; /* poll() skips fd -1 */
            fds[i + 1].events = POLLIN;
            fds[i + 1].revents = 0;
        }

        if (poll(fds, MAX_CLIENTS + 1, -1) < 0) {
            if (errno == EINTR)
                continue;
            perror("poll");
            return 1;
        }

        if (fds[0].revents & POLLIN)
            accept_client(listen_fd);

        for (int i = 0; i < MAX_CLIENTS; i++) {
            short ev = fds[i + 1].revents;
            if (clients[i].fd < 0 || ev == 0)
                continue;
            if ((ev & (POLLIN | POLLHUP | POLLERR)) && !read_client(&clients[i]))
                close_client(&clients[i]);
            else if (ev & POLLNVAL)
                close_client(&clients[i]);
        }
    }
}
