#include <math.h>

#include "geo.h"

#define EARTH_RADIUS_M 6371000.0
#define PI 3.14159265358979323846  // M_PI isn't defined under -std=c11

static double rad(double deg)
{
    return deg * PI / 180.0;
}

// The haversine formula. It treats the Earth as a ball, which is far
// more accurate than GPS needs over a campus.
double geo_distance_m(double lat1, double lon1, double lat2, double lon2)
{
    double dlat = rad(lat2 - lat1);
    double dlon = rad(lon2 - lon1);
    double a = sin(dlat / 2) * sin(dlat / 2) +
               cos(rad(lat1)) * cos(rad(lat2)) * sin(dlon / 2) * sin(dlon / 2);
    return 2 * EARTH_RADIUS_M * atan2(sqrt(a), sqrt(1 - a));
}

double geo_bearing_deg(double lat1, double lon1, double lat2, double lon2)
{
    double dlon = rad(lon2 - lon1);
    double y = sin(dlon) * cos(rad(lat2));
    double x = cos(rad(lat1)) * sin(rad(lat2)) -
               sin(rad(lat1)) * cos(rad(lat2)) * cos(dlon);
    double deg = atan2(y, x) * 180.0 / PI;  // -180 to 180
    return deg < 0 ? deg + 360.0 : deg;
}

double geo_angle_diff(double a, double b)
{
    double d = fmod(fabs(a - b), 360.0);
    return d > 180.0 ? 360.0 - d : d;
}
