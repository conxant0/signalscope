#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "protocol.h"

// Names are 1-16 letters, digits, _ or -.
static int valid_name(const char *name)
{
    int len = (int)strlen(name);
    if (len < 1 || len > NAME_LEN)
        return 0;
    for (int i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)name[i];
        if (!isalnum(ch) && ch != '_' && ch != '-')
            return 0;
    }
    return 1;
}

int parse_join(const char *line, char *name, enum role *role)
{
    // main.c never passes a line longer than LINE_LEN, so these fit.
    char cmd[LINE_LEN + 1], who[LINE_LEN + 1], what[LINE_LEN + 1];
    char extra;

    // We want exactly three words. If %c finds something after them,
    // the line is wrong. A trailing \r from some terminals is skipped
    // like any other space.
    if (sscanf(line, "%s %s %s %c", cmd, who, what, &extra) != 3)
        return 0;
    if (strcmp(cmd, "JOIN") != 0 || !valid_name(who))
        return 0;

    if (strcmp(what, "hunter") == 0)
        *role = HUNTER;
    else if (strcmp(what, "hider") == 0)
        *role = HIDER;
    else
        return 0;

    strcpy(name, who);
    return 1;
}

int parse_caught(const char *line)
{
    char cmd[LINE_LEN + 1];
    char extra;

    return sscanf(line, "%s %c", cmd, &extra) == 1 &&
           strcmp(cmd, "CAUGHT") == 0;
}

int parse_sonar(const char *line)
{
    char cmd[LINE_LEN + 1];
    char extra;

    return sscanf(line, "%s %c", cmd, &extra) == 1 &&
           strcmp(cmd, "SONAR") == 0;
}

int parse_position(const char *line, int *id, long *seq, double *lat,
                   double *lon, int *heading)
{
    char cmd[LINE_LEN + 1];
    int used = 0;

    // The five words every update has. %n tells us where they ended.
    if (sscanf(line, "%s %d %ld %lf %lf%n", cmd, id, seq, lat, lon,
               &used) != 5)
        return 0;
    if (strcmp(cmd, "POS") != 0 || *id < 1 || *seq < 1)
        return 0;

    // Written as "not inside" so NaN (which sscanf accepts) fails too.
    if (!(*lat >= -90.0 && *lat <= 90.0) ||
        !(*lon >= -180.0 && *lon <= 180.0))
        return 0;

    // After that: nothing (a hider), or one heading (the hunter).
    int h;
    char extra;
    int got = sscanf(line + used, "%d %c", &h, &extra);
    if (got == EOF) {
        *heading = -1;
        return 1;
    }
    if (got != 1 || h < 0 || h > 360)
        return 0;
    *heading = h % 360;  // the phone rounds, so 359.6 can arrive as 360
    return 1;
}

int format_joined(char *out, int id)
{
    return snprintf(out, MSG_LEN, "JOINED %d\n", id);
}

int format_error(char *out, const char *reason)
{
    return snprintf(out, MSG_LEN, "ERROR %s\n", reason);
}

int format_players(char *out, const struct player *players, int count)
{
    int len = snprintf(out, MSG_LEN, "PLAYERS %d\n", count);
    for (int i = 0; i < count; i++) {
        len += snprintf(out + len, MSG_LEN - len, "%d %s %s\n",
                        players[i].id, players[i].name,
                        players[i].role == HUNTER ? "hunter" : "hider");
    }
    return len;
}

int format_round_start(char *out, int seconds)
{
    return snprintf(out, MSG_LEN, "ROUND_START %d\n", seconds);
}

int format_caught(char *out, int id)
{
    return snprintf(out, MSG_LEN, "CAUGHT %d\n", id);
}

int format_round_end(char *out, const char *winner, const char *reason)
{
    return snprintf(out, MSG_LEN, "ROUND_END %s %s\n", winner, reason);
}

int format_sonar(char *out, int found, double distance_m, int facing)
{
    if (!found)
        return snprintf(out, MSG_LEN, "SONAR none no\n");
    return snprintf(out, MSG_LEN, "SONAR %.1f %s\n", distance_m,
                    facing ? "yes" : "no");
}

int format_area_warn(char *out, int seconds_left)
{
    return snprintf(out, MSG_LEN, "AREA_WARN %d\n", seconds_left);
}

int format_area_clear(char *out)
{
    return snprintf(out, MSG_LEN, "AREA_CLEAR\n");
}

int format_disqualified(char *out, int id)
{
    return snprintf(out, MSG_LEN, "DISQUALIFIED %d\n", id);
}
