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
    p->id = next_id++;
    strncpy(p->name, name, NAME_LEN);
    p->name[NAME_LEN] = '\0';
    p->role = role;
    p->caught = 0;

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
    for (int i = 0; i < count; i++)
        players[i].caught = 0;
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

const struct player *players_get(int *n)
{
    *n = count;
    return players;
}
