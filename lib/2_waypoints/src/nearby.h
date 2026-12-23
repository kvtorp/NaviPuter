//
// Nearby (the user, 2026-12-18): the places near a position, by the location hash. Each character more of a hash is a
// quarter of the cell before, and the zoom is the length of the position's hash taken.
//
// A collection's places come from its location index (info/lights.md, "The location index"), made on the PC: for
// each cell of the position's hash it holds a list, the places within half a side of the cell, so that a place just
// over the cell's edge is near too. The index's tree goes no deeper than a list fitting on a screen; a longer hash's
// places are those of the deepest list within its reach. The navigator's own waypoints, a few hundred, have no index:
// they are counted at each length by their distance, within the reach of its cell, one side, so that the cube's edges
// are never dealt with here. So are a collection's places when the card holds no sound copy of its location index.
//
// Kept here, for every length, are how many places it lists and the nearest of them, so that zooming back needs no
// second reading. Nothing here reads a file: the self test gives it places of its own.
//

#ifndef NAVIPUTER_NEARBY_H
#define NAVIPUTER_NEARBY_H
#include <basic_types.h>

// The lengths of a hash taken: 1, a face of the cube, to the whole hash; 0 not used
constexpr int NEARBY_LEVELS = 17;
// The nearest kept for each length: more than the screen shows, fewer than a page of memory
constexpr int NEARBY_KEPT = 30;

// Where a place is kept, to read it again when it is chosen: the navigator's own, in the main waypoint file, or a
// collection's on the card, NEARBY_COLLECTION and the collection's number after it (COLLECTIONS)
typedef uint8_t nearby_kind_t;
constexpr nearby_kind_t NEARBY_WAYPOINT = 0;
constexpr nearby_kind_t NEARBY_COLLECTION = 1;

typedef struct nearby_point_t {
    uint32_t slot;
    float distance;         // radians of arc from the position
    nearby_kind_t kind;
} nearby_point_t;

typedef struct nearby_t {
    file_string hash = {};                              // the position's
    Vector3D location = {};
    uint32_t count[NEARBY_LEVELS] = {};                 // the places listed at each length, of those read
    uint32_t pending[NEARBY_LEVELS] = {};               // and those still to read: an index's run not yet read
    uint8_t keptCount[NEARBY_LEVELS] = {};
    nearby_point_t kept[NEARBY_LEVELS][NEARBY_KEPT] = {};   // the nearest of them, nearest first
} nearby_t;

// The cells of a position's hash a collection's location index has, one a length, as far down as it goes (NaviFication
// formats/background_location_index.toml): each cell's run of places in the lists, its first record and its length,
// 127 for that many or more. A cell shorter than the collection is listed from has no run (listed_from)
typedef struct location_path_t {
    int deepest = 0;                                    // the longest cell the index has on the way; 0 for none
    int listedFrom = 1;                                 // the shortest with a run
    uint32_t first[NEARBY_LEVELS] = {};
    uint8_t length[NEARBY_LEVELS] = {};
} location_path_t;

/*
 * Opened at the widest length that fits rows, no wider than from: the length every kind listed is listed from, so that
 * a kind listed only from a longer hash is not left out of the opening view (the user, 2026-12-23)
 */
int nearby_fitting_from(const nearby_t &nearby, uint32_t rows, int from);

// Started afresh around an earth-fixed location; false for a location not set
bool nearby_start(nearby_t *nearby, const Vector3D &location);

// One place listed at one length: counted, and kept where it is among the nearest
void nearby_keep(nearby_t *nearby, int level, nearby_kind_t kind, uint32_t slot, const Vector3D &location);

// One place by its distance: listed at every length from the one given whose reach it is within
void nearby_add_near(nearby_t *nearby, nearby_kind_t kind, uint32_t slot, const Vector3D &location, int from = 1);

// The longest length listing some place, read or still to read; 0 when there is none
int nearby_deepest(const nearby_t &nearby);

// The widest view whose places all fit in so many rows (the user, 2026-12-18): the shortest length listing no more
// than that many, read or to read; the deepest where even that lists more; 0 when there is no place
int nearby_fitting(const nearby_t &nearby, uint32_t rows);

// The side of a cell of a hash of so many characters, nautical miles: a face of the cube, a quarter of the Earth,
// some 5400 nm, halved with every character after it
double nearby_cell_nm(int level);

// How far a length reaches for a place listed by its distance: a side of its cell, radians
double nearby_reach(int level);

#endif //NAVIPUTER_NEARBY_H
