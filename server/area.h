// The play area: a circle on the map (SIG-16).
#ifndef AREA_H
#define AREA_H

struct play_area {
    int enabled;     // 0 when there's no config file
    double lat, lon; // center, decimal degrees
    double radius_m;
};

// Reads "<center_lat> <center_lon> <radius_m>" from a file. Lines that
// start with # are comments. Returns 1 if it found a valid circle,
// 0 otherwise (then the play area stays off).
int area_load(const char *path, struct play_area *area);

// 1 if the point is inside the circle, or if the play area is off.
int area_contains(const struct play_area *area, double lat, double lon);

#endif
