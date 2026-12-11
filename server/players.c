#include "players.h"

#include <string.h>

/* Slots are filled in join order and stay that way. */
static struct player table[MAX_PLAYERS];
static int player_count = 0;
static int next_id = 1;

static int hunter_present(void)
{
    for (int i = 0; i < player_count; i++) {
        if (table[i].role == ROLE_HUNTER)
            return 1;
    }
    return 0;
}

enum join_result players_add(const char *name, enum role role, int *id_out)
{
    if (player_count >= MAX_PLAYERS)
        return JOIN_FULL;
    if (role == ROLE_HUNTER && hunter_present())
        return JOIN_HUNTER_TAKEN;

    struct player *p = &table[player_count++];
    p->id = next_id++;
    strncpy(p->name, name, PLAYER_NAME_MAX);
    p->name[PLAYER_NAME_MAX] = '\0';
    p->role = role;

    *id_out = p->id;
    return JOIN_OK;
}

int players_list(struct player *out)
{
    memcpy(out, table, sizeof(table[0]) * (size_t)player_count);
    return player_count;
}
