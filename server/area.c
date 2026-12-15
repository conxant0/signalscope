#include <stdio.h>

#include "area.h"
#include "geo.h"

int area_load(const char *path, struct play_area *area)
{
    area->enabled = 0;

    FILE *f = fopen(path, "r");
    if (f == NULL)
        return 0;

    char line[256];
    while (fgets(line, sizeof(line), f) != NULL) {
        double lat, lon, radius;
        char extra;

        if (line[0] == '#')
            continue;
        int got = sscanf(line, "%lf %lf %lf %c", &lat, &lon, &radius, &extra);
        if (got == EOF)
            continue;  // blank line
        if (got != 3)
            break;     // something else, so the file is wrong

        // Written as "not inside" so NaN fails too.
        if (!(lat >= -90.0 && lat <= 90.0) || !(lon >= -180.0 && lon <= 180.0)
            || !(radius > 0))
            break;

        area->lat = lat;
        area->lon = lon;
        area->radius_m = radius;
        area->enabled = 1;
        break;
    }

    fclose(f);
    return area->enabled;
}

int area_contains(const struct play_area *area, double lat, double lon)
{
    if (!area->enabled)
        return 1;
    return geo_distance_m(area->lat, area->lon, lat, lon) <= area->radius_m;
}
