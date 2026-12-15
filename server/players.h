// The player table: up to 8 players, kept in the order they joined.
#ifndef PLAYERS_H
#define PLAYERS_H

#define MAX_PLAYERS 8
#define NAME_LEN 16

enum role { HUNTER, HIDER };

struct player {
    int id;
    char name[NAME_LEN + 1];
    enum role role;
};

enum join_result { JOIN_OK, JOIN_FULL, JOIN_HUNTER_TAKEN };

// Adds a player and puts their new ID in *id.
// IDs start at 1 and never repeat while the server is running.
enum join_result players_add(const char *name, enum role role, int *id);

// Takes a player off the table. Everyone else keeps their ID and order.
void players_remove(int id);

// Gives back the table and how many players are in it.
const struct player *players_get(int *count);

// Later:
//   SIG-8 adds caught status and rounds.

#endif
