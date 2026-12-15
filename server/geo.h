// Distance and direction between two GPS points (SIG-7).
#ifndef GEO_H
#define GEO_H

// Meters between two points given in decimal degrees.
double geo_distance_m(double lat1, double lon1, double lat2, double lon2);

// Compass direction from point 1 to point 2: 0 is north, 90 is east,
// up to but not including 360.
double geo_bearing_deg(double lat1, double lon1, double lat2, double lon2);

// How far apart two compass directions are, from 0 to 180. For example
// 350 and 10 are 20 apart, not 340.
double geo_angle_diff(double a, double b);

#endif
