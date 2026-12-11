/* Wire format for the TCP game messages.
 *
 * Everything that knows what a message looks like lives in protocol.c.
 * The rest of the server works with the structs and enums below, so the
 * text format can be swapped for the final SIG-4 format in one place.
 *
 * Current format: one message per line, ending in "\n".
 *   client -> server   JOIN <name> <role>
 *   server -> joiner   JOINED <id>
 *   server -> all      PLAYERS <count>, then one "<id> <name> <role>" line each
 *   server -> sender   ERROR <code>
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stddef.h>

#include "players.h"

/* Longest line a client may send, not counting the "\n". */
#define PROTOCOL_LINE_MAX 128

/* Room for the longest message the server sends (the full player list). */
#define PROTOCOL_OUT_MAX 1024

enum msg_type {
    MSG_INVALID, /* could not be parsed */
    MSG_JOIN
};

struct client_msg {
    enum msg_type type;
    char name[PLAYER_NAME_MAX + 1];
    enum role role;
};

enum error_code {
    ERR_INVALID_MESSAGE,
    ERR_LINE_TOO_LONG,
    ERR_ALREADY_JOINED,
    ERR_GAME_FULL,
    ERR_HUNTER_TAKEN
};

/* Parse one line (without its "\n"). A trailing "\r" is ignored. */
struct client_msg protocol_parse(const char *line);

/* The format_* functions write a full message, newline included, into
 * out and return its length, or 0 if it does not fit. */
size_t protocol_format_joined(char *out, size_t cap, int player_id);
size_t protocol_format_error(char *out, size_t cap, enum error_code code);
size_t protocol_format_players(char *out, size_t cap,
                               const struct player *players, int count);

#endif
