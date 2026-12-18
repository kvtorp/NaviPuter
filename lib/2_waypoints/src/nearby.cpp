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
    memset(nearby->keptCount, 0, sizeof(nearby->keptCount));
    nearby->location = location;
    nearby->hash = location_hash(location);
    return nearby->hash.buffer[0] != 0;
}

// The characters two hashes share at their start
static int shared_start(const file_string &a, const file_string &b) {
    int n = 0;

    while (n < NEARBY_LEVELS - 1 && a.buffer[n] != 0 && a.buffer[n] == b.buffer[n]) {
        n++;
    }

    return n;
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

void nearby_add(nearby_t *nearby, const nearby_kind_t kind, const uint32_t slot, const Vector3D &location) {
    const file_string hash = location_hash(location);

    if (hash.buffer[0] == 0) {
        return;
    }

    const int shared = shared_start(nearby->hash, hash);
    const double distance = atan2(norm(cross(nearby->location, location)), dot(nearby->location, location));
    const nearby_point_t point = { slot, (float) distance, kind };

    for (int level = 0; level <= shared; level++) {
        nearby->count[level]++;
        keep(nearby, level, point);
    }
}

int nearby_deepest(const nearby_t &nearby) {
    int level = NEARBY_LEVELS - 1;

    while (level >= 0 && nearby.count[level] == 0) {
        level--;
    }

    return level;
}

int nearby_fitting(const nearby_t &nearby, const uint32_t rows) {
    const int deepest = nearby_deepest(nearby);
    int level = 0;

    // The counts only fall with a longer start, so the first that fits is the widest
    while (level < deepest && nearby.count[level] > rows) {
        level++;
    }

    return deepest < 0 ? -1 : level;
}

double nearby_cell_nm(const int level) {
    return level <= 0 ? 4 * FACE_NM : FACE_NM / pow(2.0, level - 1);
}
