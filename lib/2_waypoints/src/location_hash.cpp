#include "location_hash.h"
#include <file_formats_types.h>
#include <math.h>

static constexpr int LEVELS = LOCATION_HASH_LENGTH - 1;
static_assert(LOCATION_HASH_LENGTH == FILE_STRING_LENGTH, "The location hash fills a name's field");

// 0 to 1 with the quadratic correction that evens the cell sizes, from -1 to 1 on the face
static double corrected(const double u) {
    return u >= 0 ? 0.5 * sqrt(1 + 3 * u) : 1 - 0.5 * sqrt(1 - 3 * u);
}

// 0 to 1 as LEVELS bits; 1 itself the last cell
static uint32_t cell_bits(const double value) {
    const uint32_t cells = 1u << LEVELS;
    const double scaled = value * cells;
    return scaled >= cells - 1 ? cells - 1 : (uint32_t) scaled;
}

file_string location_hash(const Vector3D &location) {
    file_string hash = {};
    const double x = location.x;
    const double y = location.y;
    const double z = location.z;
    const double ax = fabs(x);
    const double ay = fabs(y);
    const double az = fabs(z);

    if (ax == 0 && ay == 0 && az == 0) {
        return hash;
    }

    int face = 0;
    double u = 0;
    double v = 0;

    // As the model: x wins a tie with y or z, y a tie with z
    if (ax >= ay && ax >= az) {
        face = x >= 0 ? 0 : 3;
        u = y / ax;
        v = z / ax;
    } else if (ay >= az) {
        face = y >= 0 ? 1 : 4;
        u = z / ay;
        v = x / ay;
    } else {
        face = z >= 0 ? 2 : 5;
        u = x / az;
        v = y / az;
    }

    const uint32_t s = cell_bits(corrected(u));
    const uint32_t t = cell_bits(corrected(v));
    hash.buffer[0] = (char) ('0' + face);

    for (int level = 0; level < LEVELS; level++) {
        const int bit = LEVELS - 1 - level;
        const int quarter = 2 * ((t >> bit) & 1) + ((s >> bit) & 1);
        hash.buffer[level + 1] = (char) ((level % 2 == 0 ? 'A' : '0') + quarter);
    }

    return hash;
}
