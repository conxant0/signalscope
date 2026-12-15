// How messages look on the wire. Only protocol.c knows this, so we can
// swap it for the real format once SIG-4 is done.
//
// For now it's one line per message:
//   client -> server:    JOIN <name> <role>
//   server -> joiner:    JOINED <id>
//   server -> everyone:  PLAYERS <count>, then "<id> <name> <role>" per player
//   server -> sender:    ERROR <reason>
//   hider -> server:     CAUGHT
//   server -> everyone:  ROUND_START <duration_sec>
//   server -> everyone:  CAUGHT <id>
//   server -> everyone:  ROUND_END <hunter|hiders> <reason>
//   hunter -> server:    SONAR
//   server -> hunter:    SONAR <distance_m|none> <yes|no>
//   server -> player:    AREA_WARN <seconds_left>
//   server -> player:    AREA_CLEAR
//   server -> everyone:  DISQUALIFIED <id>
//
// Over UDP, from the relay (SIG-5). The relay adds the player's ID:
//   relay -> server:     POS <id> <seq> <lat> <lon> [heading]
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "players.h"

#define LINE_LEN 128  // longest line we take from a client
#define MSG_LEN 1024  // enough room for the whole player list

// Reads a JOIN line. Returns 1 and fills in name and role if it's valid.
int parse_join(const char *line, char *name, enum role *role);

// Returns 1 if the line is just CAUGHT.
int parse_caught(const char *line);

// Returns 1 if the line is just SONAR.
int parse_sonar(const char *line);

// Reads a POS packet. Returns 1 and fills in the fields if it's valid.
// heading is only sent by the hunter; it's set to -1 when missing.
int parse_position(const char *line, int *id, long *seq, double *lat,
                   double *lon, int *heading);

// Each of these writes a message into out (MSG_LEN bytes) and returns
// its length.
int format_joined(char *out, int id);
int format_error(char *out, const char *reason);
int format_players(char *out, const struct player *players, int count);
int format_round_start(char *out, int seconds);
int format_caught(char *out, int id);
int format_round_end(char *out, const char *winner, const char *reason);

// found is 0 when there's no hider to point at; then it sends
// "SONAR none no" and ignores distance and facing.
int format_sonar(char *out, int found, double distance_m, int facing);
int format_area_warn(char *out, int seconds_left);
int format_area_clear(char *out);
int format_disqualified(char *out, int id);

#endif
