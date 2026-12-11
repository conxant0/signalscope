/* The player table: who has joined and with which role. */
#ifndef PLAYERS_H
#define PLAYERS_H

#define MAX_PLAYERS 8
#define PLAYER_NAME_MAX 16

enum role {
    ROLE_HUNTER,
    ROLE_HIDER
};

struct player {
    int id;
    char name[PLAYER_NAME_MAX + 1];
    enum role role;
};

enum join_result {
    JOIN_OK,
    JOIN_FULL,
    JOIN_HUNTER_TAKEN
};

/* Add a player. On JOIN_OK, *id_out gets the new player's ID.
 * IDs start at 1 and are never reused while the server runs. */
enum join_result players_add(const char *name, enum role role, int *id_out);

/* Copy the current players, in join order, into out (room for
 * MAX_PLAYERS). Returns how many were copied. */
int players_list(struct player *out);

/* Not built yet:
 *   SIG-18 (disconnects) adds players_remove(id).
 *   SIG-8 (caught and rounds) adds a per-player status. */

#endif
