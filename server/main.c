// Signalscope server: players join over TCP and everyone gets the player
// list (SIG-6). Typing "start" here starts a round (SIG-8). Position
// updates come in over UDP on the same port number (SIG-5), the hunter
// asks for sonar over TCP (SIG-7), and anyone who stays outside the play
// area for 10 s is disqualified (SIG-16).
//
// No threads. poll() waits on the listening socket, the UDP socket and
// every client at once, and we handle whichever one has something to
// read.
//
// Run: ./signalscope-server [port] [round_seconds] [play_area_file]

// Linux hides the socket and poll functions under -std=c11 without this.
#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "area.h"
#include "geo.h"
#include "players.h"
#include "protocol.h"

#define DEFAULT_PORT 5137
#define DEFAULT_ROUND_SECONDS 600

// SIG-7: the hunter "faces" a hider when their heading is this close to
// the direction of that hider.
#define FACING_DEGREES 45.0

// SIG-16: seconds outside the play area before a player is disqualified.
#define OUTSIDE_LIMIT_SEC 10.0
#define DEFAULT_AREA_FILE "play_area.conf"

// More connections than players, so a 9th person can still connect and
// be told the game is full.
#define MAX_CLIENTS 16

struct client {
    int fd;         // -1 means this slot is free
    int player_id;  // 0 until they join
    char line[LINE_LEN + 1];
    int len;        // how much of the current line we have so far
};

static struct client clients[MAX_CLIENTS];

// Seconds on a clock that only goes forward, even if the laptop's time
// changes. Only differences between two readings mean anything.
static double now_seconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int round_seconds = DEFAULT_ROUND_SECONDS;
static struct play_area area;
static time_t round_end_time = 0;  // 0 means no round is running
static int show_positions = 0;

static void send_error(struct client *c, const char *reason)
{
    char msg[MSG_LEN];
    send(c->fd, msg, format_error(msg, reason), 0);
}

static void send_to_all(const char *msg, int len)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd != -1)
            send(clients[i].fd, msg, len, 0);
    }
}

static void send_to_player(int id, const char *msg, int len)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd != -1 && clients[i].player_id == id)
            send(clients[i].fd, msg, len, 0);
    }
}

static void send_players_to_all(void)
{
    int count;
    const struct player *players = players_get(&count);

    char msg[MSG_LEN];
    int len = format_players(msg, players, count);
    send_to_all(msg, len);
}

// Hiders who aren't caught or disqualified yet.
static int count_hiders_left(void)
{
    int count, left = 0;
    const struct player *players = players_get(&count);

    for (int i = 0; i < count; i++) {
        if (players[i].role == HIDER && !players[i].caught &&
            !players[i].disqualified)
            left++;
    }
    return left;
}

// 1 if any hider was disqualified this round, 0 if not, so the round's
// end can say "eliminated" instead of "caught".
static int any_hider_disqualified(void)
{
    int count;
    const struct player *players = players_get(&count);

    for (int i = 0; i < count; i++) {
        if (players[i].role == HIDER && players[i].disqualified)
            return 1;
    }
    return 0;
}

// 1 if any hider was caught this round.
static int any_hider_caught(void)
{
    int count;
    const struct player *players = players_get(&count);

    for (int i = 0; i < count; i++) {
        if (players[i].role == HIDER && players[i].caught)
            return 1;
    }
    return 0;
}

static int hunter_disqualified(void)
{
    int count;
    const struct player *players = players_get(&count);

    for (int i = 0; i < count; i++) {
        if (players[i].role == HUNTER && players[i].disqualified)
            return 1;
    }
    return 0;
}

static int has_hunter(void)
{
    int count;
    const struct player *players = players_get(&count);

    for (int i = 0; i < count; i++) {
        if (players[i].role == HUNTER)
            return 1;
    }
    return 0;
}

static void start_round(void)
{
    if (round_end_time != 0) {
        printf("a round is already running\n");
        return;
    }

    players_reset_caught();
    if (!has_hunter() || count_hiders_left() == 0) {
        printf("need a hunter and at least one hider to start\n");
        return;
    }

    round_end_time = time(NULL) + round_seconds;

    char msg[MSG_LEN];
    send_to_all(msg, format_round_start(msg, round_seconds));
    printf("round started: %d seconds\n", round_seconds);
}

static void end_round(const char *winner, const char *reason)
{
    round_end_time = 0;

    char msg[MSG_LEN];
    send_to_all(msg, format_round_end(msg, winner, reason));
    printf("round over: %s win (%s)\n", winner, reason);
}

// Ends the round if someone has won. Does nothing between rounds.
static void check_round_end(void)
{
    if (round_end_time == 0)
        return;

    if (hunter_disqualified())
        end_round("hiders", "seeker_disqualified");
    else if (!has_hunter())
        end_round("hiders", "seeker_disconnected");  // hunter's phone left, nobody can hunt
    else if (count_hiders_left() == 0 && any_hider_disqualified())
        end_round("hunter", "all_hiders_eliminated");
    else if (count_hiders_left() == 0 && any_hider_caught())
        end_round("hunter", "all_hiders_caught");
    else if (count_hiders_left() == 0)
        end_round("hunter", "no_active_hiders");  // every hider left the game
    else if (time(NULL) >= round_end_time)
        end_round("hiders", "time_up");
}

static void handle_caught(struct client *c)
{
    int count;
    const struct player *players = players_get(&count);
    const struct player *me = NULL;

    for (int i = 0; i < count; i++) {
        if (players[i].id == c->player_id)
            me = &players[i];
    }

    if (me == NULL || me->role != HIDER) {
        send_error(c, "not_authorized");
        return;
    }
    if (round_end_time == 0) {
        send_error(c, "round_not_active");
        return;
    }
    if (me->caught) {
        send_error(c, "already_caught");
        return;
    }
    if (me->disqualified) {
        send_error(c, "disqualified");
        return;
    }

    players_set_caught(me->id);

    char msg[MSG_LEN];
    send_to_all(msg, format_caught(msg, me->id));
    printf("player %d caught: %s\n", me->id, me->name);

    check_round_end();
}

// SIG-7. The hunter's phone asks every 2 s, even before a round starts,
// so anything that isn't an error gets a SONAR reply, "none" if there's
// no hider to point at.
static void handle_sonar(struct client *c)
{
    int count;
    const struct player *players = players_get(&count);
    const struct player *me = NULL;

    for (int i = 0; i < count; i++) {
        if (players[i].id == c->player_id)
            me = &players[i];
    }

    if (me == NULL || me->role != HUNTER) {
        send_error(c, "not_authorized");
        return;
    }

    // Find the nearest hider we can point at: not caught, not
    // disqualified, still sending positions, and with at least one
    // position.
    const struct player *nearest = NULL;
    double best = 0;

    if (round_end_time != 0 && me->has_position) {
        for (int i = 0; i < count; i++) {
            const struct player *p = &players[i];
            if (p->role != HIDER || p->caught || p->disqualified || p->gone ||
                !p->has_position)
                continue;

            double d = geo_distance_m(me->lat, me->lon, p->lat, p->lon);
            if (nearest == NULL || d < best) {
                nearest = p;
                best = d;
            }
        }
    }

    char msg[MSG_LEN];
    if (nearest == NULL) {
        send(c->fd, msg, format_sonar(msg, 0, 0, 0), 0);
        return;
    }

    // Without a compass heading we can't say they're facing anyone.
    int facing = 0;
    if (me->heading >= 0) {
        double toward = geo_bearing_deg(me->lat, me->lon, nearest->lat,
                                        nearest->lon);
        facing = geo_angle_diff(me->heading, toward) <= FACING_DEGREES;
    }

    send(c->fd, msg, format_sonar(msg, 1, best, facing), 0);
}

static void handle_line(struct client *c)
{
    char name[NAME_LEN + 1];
    enum role role;
    int id;

    if (parse_caught(c->line)) {
        handle_caught(c);
        return;
    }
    if (parse_sonar(c->line)) {
        handle_sonar(c);
        return;
    }
    if (!parse_join(c->line, name, &role)) {
        send_error(c, "invalid_message");
        return;
    }
    if (c->player_id != 0) {
        send_error(c, "already_joined");
        return;
    }
    if (round_end_time != 0) {
        send_error(c, "round_in_progress");
        return;
    }

    switch (players_add(name, role, &id)) {
    case JOIN_FULL:
        send_error(c, "game_full");
        return;
    case JOIN_HUNTER_TAKEN:
        send_error(c, "hunter_taken");
        return;
    case JOIN_OK:
        break;
    }

    c->player_id = id;

    // The new player gets their ID first, then everyone gets the list.
    char msg[MSG_LEN];
    send(c->fd, msg, format_joined(msg, id), 0);
    send_players_to_all();

    printf("player %d joined: %s\n", id, name);
}

// Reads what the client sent. Handles every full line in it and keeps
// any half line for next time. Returns 0 if we should close them.
static int read_client(struct client *c)
{
    char buf[256];
    int n = (int)recv(c->fd, buf, sizeof(buf), 0);
    if (n <= 0)
        return 0;  // they hung up, or the connection broke

    for (int i = 0; i < n; i++) {
        if (buf[i] == '\n') {
            c->line[c->len] = '\0';
            handle_line(c);
            c->len = 0;
        } else if (c->len < LINE_LEN) {
            c->line[c->len++] = buf[i];
        } else {
            return 0;  // line too long, drop them
        }
    }
    return 1;
}

// Takes a player off the list and tells everyone still connected.
static void remove_player(int id)
{
    int count;
    const struct player *players = players_get(&count);

    for (int i = 0; i < count; i++) {
        if (players[i].id == id)
            printf("player %d (%s) left\n", id, players[i].name);
    }

    players_remove(id);
    send_players_to_all();
}

static void close_client(struct client *c)
{
    int id = c->player_id;

    printf("connection %d closed\n", c->fd);
    close(c->fd);
    c->fd = -1;
    c->player_id = 0;
    c->len = 0;

    // 0 means they never joined, so the list didn't change.
    if (id != 0)
        remove_player(id);
}

static void accept_client(int listener)
{
    int fd = accept(listener, NULL, NULL);
    if (fd < 0)
        return;

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd == -1) {
            clients[i].fd = fd;
            clients[i].player_id = 0;
            clients[i].len = 0;
            printf("connection %d opened\n", fd);
            return;
        }
    }
    close(fd);  // every slot is taken
}

// SIG-16. Players who are still in the round: not caught and not
// disqualified.
static int in_play(const struct player *p)
{
    return round_end_time != 0 && area.enabled && !p->caught &&
           !p->disqualified;
}

// Runs on every new position. Warns a player the moment they're outside,
// and again with each outside update so their countdown stays right.
static void check_area_position(int id)
{
    struct player *p = players_find(id);
    if (p == NULL || !in_play(p))
        return;

    char msg[MSG_LEN];
    if (area_contains(&area, p->lat, p->lon)) {
        if (p->outside) {
            p->outside = 0;
            p->outside_sec = 0;  // coming back in resets the countdown
            send_to_player(id, msg, format_area_clear(msg));
            printf("player %d is back inside the play area\n", id);
        }
        return;
    }

    if (!p->outside) {
        p->outside = 1;
        p->outside_sec = 0;
        printf("player %d left the play area\n", id);
    }

    // Round up, and never say 0 before they're actually out.
    int left = (int)(OUTSIDE_LIMIT_SEC - p->outside_sec + 0.999);
    if (left < 1)
        left = 1;
    send_to_player(id, msg, format_area_warn(msg, left));
}

static void disqualify(struct player *p)
{
    p->disqualified = 1;
    p->outside = 0;

    char msg[MSG_LEN];
    send_to_all(msg, format_disqualified(msg, p->id));
    printf("player %d disqualified: %s\n", p->id, p->name);

    check_round_end();
}

// Runs once a second. Time only counts while the player's position is
// fresh; a gone phone's countdown is paused until it sends again.
static void check_area_time(void)
{
    static double last = 0;
    double now = now_seconds();
    double dt = last == 0 ? 0 : now - last;
    last = now;
    if (dt > 2.0)
        dt = 2.0;  // don't jump ahead if the loop was held up

    int count;
    const struct player *all = players_get(&count);
    for (int i = 0; i < count; i++) {
        struct player *p = players_find(all[i].id);
        if (!in_play(p) || !p->outside || p->gone)
            continue;

        p->outside_sec += dt;
        if (p->outside_sec >= OUTSIDE_LIMIT_SEC) {
            disqualify(p);
            if (round_end_time == 0)
                return;  // that ended the round
        }
    }
}

// One UDP packet is one position update. We never reply over UDP.
static void read_position(int udp)
{
    char buf[LINE_LEN + 2];
    int n = (int)recv(udp, buf, sizeof(buf) - 1, 0);
    if (n <= 0 || n > LINE_LEN)
        return;  // empty or too long, ignore it
    buf[n] = '\0';

    int id, heading;
    long seq;
    double lat, lon;
    if (!parse_position(buf, &id, &seq, &lat, &lon, &heading)) {
        if (show_positions)
            printf("bad position packet ignored\n");
        return;
    }

    switch (players_update_position(id, seq, lat, lon, heading,
                                    now_seconds())) {
    case POSITION_UNKNOWN_PLAYER:
        if (show_positions)
            printf("position for unknown player %d ignored\n", id);
        return;
    case POSITION_OLD:
        return;  // late or repeated packet, nothing to do
    case POSITION_BACK:
        printf("player %d is back\n", id);
        break;
    case POSITION_OK:
        break;
    }

    if (show_positions && heading >= 0)
        printf("player %d #%ld at %.6f, %.6f facing %d\n", id, seq, lat,
               lon, heading);
    else if (show_positions)
        printf("player %d #%ld at %.6f, %.6f\n", id, seq, lat, lon);

    check_area_position(id);
}

static void check_gone(void)
{
    int ids[MAX_PLAYERS];
    int n = players_check_gone(now_seconds(), ids);
    for (int i = 0; i < n; i++)
        printf("player %d is gone (no position for %.0f s)\n", ids[i],
               GONE_AFTER_SEC);
}

// Reads what the operator typed. Returns 0 once stdin is closed.
static int read_stdin(void)
{
    char buf[64];
    int n = (int)read(STDIN_FILENO, buf, sizeof(buf) - 1);
    if (n <= 0)
        return 0;

    buf[n] = '\0';
    if (strcmp(buf, "start\n") == 0) {
        start_round();
    } else if (strcmp(buf, "positions\n") == 0) {
        show_positions = !show_positions;
        printf("position lines %s\n", show_positions ? "on" : "off");
    } else {
        printf("type \"start\" to start a round, \"positions\" to show or "
               "hide position lines\n");
    }
    return 1;
}

static int open_listener(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    // Lets us restart the server right away on the same port.
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (fd < 0 || bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
        listen(fd, 8) < 0) {
        perror("can't listen");
        exit(1);
    }
    return fd;
}

static int open_udp(int port)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (fd < 0 || bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("can't open UDP port");
        exit(1);
    }
    return fd;
}

int main(int argc, char **argv)
{
    int port = argc > 1 ? atoi(argv[1]) : DEFAULT_PORT;
    if (argc > 2)
        round_seconds = atoi(argv[2]);
    if (port < 1 || port > 65535 || round_seconds < 1) {
        fprintf(stderr, "usage: %s [port] [round_seconds] [play_area_file]\n",
                argv[0]);
        return 1;
    }

    const char *area_file = argc > 3 ? argv[3] : DEFAULT_AREA_FILE;
    if (area_load(area_file, &area))
        printf("play area: %.6f, %.6f, radius %.0f m (from %s)\n", area.lat,
               area.lon, area.radius_m, area_file);
    else
        printf("play area: OFF (no valid %s, see play_area.conf.example)\n",
               area_file);

    // Without this, sending to someone who already closed nc kills the
    // whole server.
    signal(SIGPIPE, SIG_IGN);

    for (int i = 0; i < MAX_CLIENTS; i++)
        clients[i].fd = -1;

    int listener = open_listener(port);
    int udp = open_udp(port);
    printf("listening on TCP and UDP port %d\n", port);
    printf("type \"start\" to start a round, \"positions\" to show or "
           "hide position lines\n");

    int stdin_fd = STDIN_FILENO;

    for (;;) {
        // fds[0] is the listener, fds[i + 1] is clients[i], then the
        // keyboard, then the UDP socket.
        struct pollfd fds[MAX_CLIENTS + 3];
        fds[0].fd = listener;
        fds[0].events = POLLIN;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            fds[i + 1].fd = clients[i].fd;  // poll() skips -1
            fds[i + 1].events = POLLIN;
        }

        fds[MAX_CLIENTS + 1].fd = stdin_fd;
        fds[MAX_CLIENTS + 1].events = POLLIN;

        fds[MAX_CLIENTS + 2].fd = udp;
        fds[MAX_CLIENTS + 2].events = POLLIN;

        // Wake up every second so we notice when time runs out and when
        // a phone stops sending positions.
        if (poll(fds, MAX_CLIENTS + 3, 1000) < 0)
            continue;

        check_round_end();
        check_gone();
        check_area_time();

        if (fds[0].revents & POLLIN)
            accept_client(listener);

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (fds[i + 1].revents != 0 && !read_client(&clients[i]))
                close_client(&clients[i]);
        }

        if (fds[MAX_CLIENTS + 1].revents != 0 && !read_stdin())
            stdin_fd = -1;  // closed, so stop checking it

        if (fds[MAX_CLIENTS + 2].revents & POLLIN)
            read_position(udp);
    }
}
