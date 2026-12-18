//
// Nearby (the user, 2026-12-18): the places near a position, by the location hash. Places near each other share the
// start of their hashes; each character more is a quarter of the cell before. So the places near a position are those
// whose hashes begin as its own does: found by taking characters off the end of its hash until some place shares
// what is left, and zoomed by putting characters back on or taking more off.
//
// The places are given one at a time, read from wherever they are kept (the navigator's waypoints, the lights); kept
// here, for every length of the shared start, are how many places share it and the nearest of them, so that zooming
// needs no second reading. Nothing here reads a file: the self test gives it places of its own.
//

#ifndef NAVIPUTER_NEARBY_H
#define NAVIPUTER_NEARBY_H
#include <basic_types.h>

// The lengths of a shared start: 0, every place, to the whole hash
constexpr int NEARBY_LEVELS = 17;
// The nearest kept for each length: more than the screen shows, fewer than a page of memory
constexpr int NEARBY_KEPT = 30;

// Where a place is kept, to read it again when it is chosen
typedef enum nearby_kind_t : uint8_t {
    NEARBY_WAYPOINT,        // the navigator's own, in the main waypoint file
    NEARBY_LIGHT            // a light, in the collection on the card
} nearby_kind_t;

typedef struct nearby_point_t {
    uint32_t slot;
    float distance;         // radians of arc from the position
    nearby_kind_t kind;
} nearby_point_t;

typedef struct nearby_t {
    file_string hash = {};                              // the position's
    Vector3D location = {};
    uint32_t count[NEARBY_LEVELS] = {};                 // the places sharing at least so many characters
    uint8_t keptCount[NEARBY_LEVELS] = {};
    nearby_point_t kept[NEARBY_LEVELS][NEARBY_KEPT] = {};   // the nearest of them, nearest first
} nearby_t;

// Started afresh around an earth-fixed location; false for a location not set
bool nearby_start(nearby_t *nearby, const Vector3D &location);

// One place, at its location: counted at every length its hash shares, and kept where it is among the nearest
void nearby_add(nearby_t *nearby, nearby_kind_t kind, uint32_t slot, const Vector3D &location);

// The longest start some place shares; -1 when no place was given
int nearby_deepest(const nearby_t &nearby);

// The widest view whose places all fit in so many rows (the user, 2026-12-18): the shortest start shared by no more
// than that many; the longest start shared where even that has more; -1 when no place was given
int nearby_fitting(const nearby_t &nearby, uint32_t rows);

// The side of a cell of a start of so many characters, nautical miles: a face of the cube, a quarter of the Earth,
// some 5400 nm, halved with every character after it; the whole Earth for none
double nearby_cell_nm(int level);

#endif //NAVIPUTER_NEARBY_H
