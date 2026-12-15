#include <string.h>

#include "players.h"

static struct player players[MAX_PLAYERS];
static int count = 0;
static int next_id = 1;

enum join_result players_add(const char *name, enum role role, int *id)
{
    if (count == MAX_PLAYERS)
        return JOIN_FULL;

    // Only one hunter per game.
    if (role == HUNTER) {
        for (int i = 0; i < count; i++) {
            if (players[i].role == HUNTER)
                return JOIN_HUNTER_TAKEN;
        }
    }

    struct player *p = &players[count++];
    memset(p, 0, sizeof(*p));  // not caught, no position yet
    p->heading = -1;
    p->id = next_id++;
    strncpy(p->name, name, NAME_LEN);
    p->name[NAME_LEN] = '\0';
    p->role = role;

    *id = p->id;
    return JOIN_OK;
}

void players_set_caught(int id)
{
    for (int i = 0; i < count; i++) {
        if (players[i].id == id)
            players[i].caught = 1;
    }
}

void players_reset_caught(void)
{
    for (int i = 0; i < count; i++) {
        players[i].caught = 0;
        players[i].disqualified = 0;
        players[i].outside = 0;
        players[i].outside_sec = 0;
    }
}

void players_remove(int id)
{
    for (int i = 0; i < count; i++) {
        if (players[i].id == id) {
            // Move everyone after them up one spot.
            for (int j = i; j < count - 1; j++)
                players[j] = players[j + 1];
            count--;
            return;
        }
    }
}

struct player *players_find(int id)
{
    for (int i = 0; i < count; i++) {
        if (players[i].id == id)
            return &players[i];
    }
    return NULL;
}

enum position_result players_update_position(int id, long seq, double lat,
                                             double lon, int heading,
                                             double now)
{
    struct player *p = NULL;
    for (int i = 0; i < count; i++) {
        if (players[i].id == id)
            p = &players[i];
    }
    if (p == NULL)
        return POSITION_UNKNOWN_PLAYER;

    // UDP can deliver packets late or twice. Keep only newer ones.
    if (p->has_position && seq <= p->seq)
        return POSITION_OLD;

    int was_gone = p->gone;
    p->has_position = 1;
    p->seq = seq;
    p->lat = lat;
    p->lon = lon;
    p->heading = heading;
    p->last_update = now;
    p->gone = 0;
    return was_gone ? POSITION_BACK : POSITION_OK;
}

int players_check_gone(double now, int *gone_ids)
{
    int n = 0;
    for (int i = 0; i < count; i++) {
        struct player *p = &players[i];
        // The clock starts at their first update, so a phone still
        // waiting for a GPS fix isn't called gone.
        if (p->has_position && !p->gone &&
            now - p->last_update > GONE_AFTER_SEC) {
            p->gone = 1;
            gone_ids[n++] = p->id;
        }
    }
    return n;
}

const struct player *players_get(int *n)
{
    *n = count;
    return players;
}
