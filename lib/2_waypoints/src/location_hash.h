//
// The location hash (info/waypoints.md, info/lights.md): 16 characters for a place, so that places near each other
// share a prefix. The device's mirror of NaviFication's one model (navification/location_hash.py), the same steps in
// the same order in double precision, tested on the values the model gives (LOCATION_HASH_TESTS, generated).
//
// The largest component of the location vector, with its sign, picks a face of the cube, 0 +x, 1 +y, 2 +z, 3 -x,
// 4 -y, 5 -z; the two others after it, divided by its size, give (u, v), corrected to even the cell sizes; then each
// character is one of the four quarters of the cell before. The alphabet alternates digits and letters, so that the
// eye can count the places: the face 0 to 5, then A to D, 0 to 3, A to D ... as 3B2A0D1C...
//

#ifndef NAVIPUTER_LOCATION_HASH_H
#define NAVIPUTER_LOCATION_HASH_H
#include <basic_types.h>

// The hash of an earth-fixed geocentric unit vector; empty for the zero vector, a position not set
file_string location_hash(const Vector3D &location);

#endif //NAVIPUTER_LOCATION_HASH_H
