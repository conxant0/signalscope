// The player table: up to 8 players, kept in the order they joined.
#ifndef PLAYERS_H
#define PLAYERS_H

#define MAX_PLAYERS 8
#define NAME_LEN 16

enum role { HUNTER, HIDER };

// SIG-5: a player counts as gone after this long with no position.
#define GONE_AFTER_SEC 5.0

struct player {
    int id;
    char name[NAME_LEN + 1];
    enum role role;
    int caught;  // 1 once they're out for this round

    // Latest position from UDP (SIG-5). All 0 until the first update.
    int has_position;
    long seq;            // sequence number of the update we kept
    double lat, lon;     // decimal degrees
    int heading;         // 0-359, or -1 if they didn't send one
    double last_update;  // when it arrived, in seconds (see main.c)
    int gone;            // 1 after GONE_AFTER_SEC with no update

    // Play area (SIG-16). Reset at the start of each round.
    int disqualified;    // 1 once they're out for leaving the area
    int outside;         // 1 while their latest position is outside
    double outside_sec;  // seconds counted outside since they left
};

enum join_result { JOIN_OK, JOIN_FULL, JOIN_HUNTER_TAKEN };

enum position_result {
    POSITION_OK,              // saved
    POSITION_BACK,            // saved, and they were gone until now
    POSITION_OLD,             // seq not higher than the last one, ignored
    POSITION_UNKNOWN_PLAYER   // no player with that ID, ignored
};

// Adds a player and puts their new ID in *id.
// IDs start at 1 and never repeat while the server is running.
enum join_result players_add(const char *name, enum role role, int *id);

// Takes a player off the table. Everyone else keeps their ID and order.
void players_remove(int id);

// Gives back the table and how many players are in it.
const struct player *players_get(int *count);

// Marks one player as caught.
void players_set_caught(int id);

// Clears everyone's caught, disqualified and outside state for a new
// round.
void players_reset_caught(void);

// The player with this ID, or NULL. The caller may change it.
struct player *players_find(int id);

// Saves a position update if it's newer than the last one we kept.
// heading is -1 when the update didn't have one. now is the current
// time in seconds.
enum position_result players_update_position(int id, long seq, double lat,
                                             double lon, int heading,
                                             double now);

// Marks players gone when their last update is more than GONE_AFTER_SEC
// old. Writes the IDs of players who just became gone into gone_ids
// (room for MAX_PLAYERS) and returns how many there are.
int players_check_gone(double now, int *gone_ids);

#endif
