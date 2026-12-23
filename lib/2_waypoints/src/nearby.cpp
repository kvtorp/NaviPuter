#include "nearby.h"
#include "location_hash.h"
#include <vector.h>
#include <math.h>
#include <string.h>

// The face of the cube spans a quarter of a great circle
static constexpr double FACE_NM = 90.0 * 60.0;

bool nearby_start(nearby_t *nearby, const Vector3D &location) {
    // Cleared where it is: a fresh nearby_t to copy from would take its 6 KB of the loop's stack of 8
    memset(nearby->count, 0, sizeof(nearby->count));
    memset(nearby->pending, 0, sizeof(nearby->pending));
    memset(nearby->keptCount, 0, sizeof(nearby->keptCount));
    nearby->location = location;
    nearby->hash = location_hash(location);
    return nearby->hash.buffer[0] != 0;
}

static double distance_from(const nearby_t &nearby, const Vector3D &location) {
    return atan2(norm(cross(nearby.location, location)), dot(nearby.location, location));
}

// The point put among the nearest of one length, where it is near enough: the farther moved down, the farthest of a
// full list falling off
static void keep(nearby_t *nearby, const int level, const nearby_point_t &point) {
    uint8_t &count = nearby->keptCount[level];
    nearby_point_t *kept = nearby->kept[level];

    if (count == NEARBY_KEPT && point.distance >= kept[NEARBY_KEPT - 1].distance) {
        return;
    }

    int at = count < NEARBY_KEPT ? count : NEARBY_KEPT - 1;

    while (at > 0 && kept[at - 1].distance > point.distance) {
        kept[at] = kept[at - 1];
        at--;
    }

    kept[at] = point;
    count += count < NEARBY_KEPT ? 1 : 0;
}

void nearby_keep(nearby_t *nearby, const int level, const nearby_kind_t kind, const uint32_t slot,
                 const Vector3D &location) {
    if (level < 1 || level >= NEARBY_LEVELS) {
        return;
    }

    nearby->count[level]++;
    keep(nearby, level, { slot, (float) distance_from(*nearby, location), kind });
}

void nearby_add_near(nearby_t *nearby, const nearby_kind_t kind, const uint32_t slot, const Vector3D &location,
                     const int from) {
    const double distance = distance_from(*nearby, location);
    const nearby_point_t point = { slot, (float) distance, kind };

    // The reach halves with every length: the first beyond it ends the place's lengths
    for (int level = from < 1 ? 1 : from; level < NEARBY_LEVELS && distance <= nearby_reach(level); level++) {
        nearby->count[level]++;
        keep(nearby, level, point);
    }
}

int nearby_deepest(const nearby_t &nearby) {
    int level = NEARBY_LEVELS - 1;

    while (level >= 1 && nearby.count[level] + nearby.pending[level] == 0) {
        level--;
    }

    return level;
}

int nearby_fitting(const nearby_t &nearby, const uint32_t rows) {
    return nearby_fitting_from(nearby, rows, 1);
}

int nearby_fitting_from(const nearby_t &nearby, const uint32_t rows, const int from) {
    const int deepest = nearby_deepest(nearby);
    int level = from < 1 ? 1 : from > deepest ? deepest : from;

    // The counts only fall with a longer hash, so the first that fits is the widest
    while (level < deepest && nearby.count[level] + nearby.pending[level] > rows) {
        level++;
    }

    return deepest < 1 ? 0 : level;
}

double nearby_cell_nm(const int level) {
    return FACE_NM / pow(2.0, (level < 1 ? 1 : level) - 1);
}

double nearby_reach(const int level) {
    return nearby_cell_nm(level) / 60.0 * M_PI / 180.0;
}
