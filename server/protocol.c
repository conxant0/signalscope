#define _POSIX_C_SOURCE 200809L

#include "protocol.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define TOKEN_SEPS " \t"

static int valid_name(const char *s)
{
    size_t len = strlen(s);
    if (len == 0 || len > PLAYER_NAME_MAX)
        return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!isalnum(c) && c != '_' && c != '-')
            return 0;
    }
    return 1;
}

static int parse_role(const char *s, enum role *out)
{
    if (strcmp(s, "hunter") == 0) {
        *out = ROLE_HUNTER;
        return 1;
    }
    if (strcmp(s, "hider") == 0) {
        *out = ROLE_HIDER;
        return 1;
    }
    return 0;
}

static const char *role_text(enum role r)
{
    return r == ROLE_HUNTER ? "hunter" : "hider";
}

struct client_msg protocol_parse(const char *line)
{
    struct client_msg msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = MSG_INVALID;

    /* Work on a copy because strtok_r writes into the string. */
    char copy[PROTOCOL_LINE_MAX + 1];
    size_t len = strlen(line);
    if (len > PROTOCOL_LINE_MAX)
        return msg;
    memcpy(copy, line, len + 1);
    if (len > 0 && copy[len - 1] == '\r')
        copy[len - 1] = '\0';

    char *save = NULL;
    char *cmd = strtok_r(copy, TOKEN_SEPS, &save);
    char *name = strtok_r(NULL, TOKEN_SEPS, &save);
    char *role = strtok_r(NULL, TOKEN_SEPS, &save);
    char *extra = strtok_r(NULL, TOKEN_SEPS, &save);

    if (cmd == NULL || strcmp(cmd, "JOIN") != 0)
        return msg;
    if (name == NULL || role == NULL || extra != NULL)
        return msg;
    if (!valid_name(name) || !parse_role(role, &msg.role))
        return msg;

    memcpy(msg.name, name, strlen(name) + 1);
    msg.type = MSG_JOIN;
    return msg;
}

/* Turn snprintf's result into the length written, or 0 if it did not fit. */
static size_t fits(size_t cap, int n)
{
    if (n < 0 || (size_t)n >= cap)
        return 0;
    return (size_t)n;
}

size_t protocol_format_joined(char *out, size_t cap, int player_id)
{
    return fits(cap, snprintf(out, cap, "JOINED %d\n", player_id));
}

size_t protocol_format_error(char *out, size_t cap, enum error_code code)
{
    const char *text = "invalid_message";
    switch (code) {
    case ERR_INVALID_MESSAGE: text = "invalid_message"; break;
    case ERR_LINE_TOO_LONG:   text = "line_too_long"; break;
    case ERR_ALREADY_JOINED:  text = "already_joined"; break;
    case ERR_GAME_FULL:       text = "game_full"; break;
    case ERR_HUNTER_TAKEN:    text = "hunter_taken"; break;
    }
    return fits(cap, snprintf(out, cap, "ERROR %s\n", text));
}

size_t protocol_format_players(char *out, size_t cap,
                               const struct player *players, int count)
{
    size_t used = fits(cap, snprintf(out, cap, "PLAYERS %d\n", count));
    if (used == 0)
        return 0;

    for (int i = 0; i < count; i++) {
        size_t n = fits(cap - used,
                        snprintf(out + used, cap - used, "%d %s %s\n",
                                players[i].id, players[i].name,
                                role_text(players[i].role)));
        if (n == 0)
            return 0;
        used += n;
    }
    return used;
}
