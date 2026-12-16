//
// The self test of the geodesy: positions on the ellipsoid, great circles, and rhumb lines against references
// computed independently, in geodesy_references_test.cpp, made by tools/make_test_references.py
//

#ifndef NAVIPUTER_GEODESY_TEST_H
#define NAVIPUTER_GEODESY_TEST_H

#include <stddef.h>

struct self_test_t;

void test_geodesy(self_test_t *test);

// From one position to another: the course, degrees true, and the distance, nm, along the rhumb line
typedef struct rhumb_inverse_reference_t {
    const char *name;
    double fromLatitude;
    double fromLongitude;
    double toLatitude;
    double toLongitude;
    double course;
    double distance;
} rhumb_inverse_reference_t;

// From a position, along a course for a distance: the latitude and longitude reached
typedef struct rhumb_direct_reference_t {
    const char *name;
    double fromLatitude;
    double fromLongitude;
    double course;
    double distance;
    double toLatitude;
    double toLongitude;
} rhumb_direct_reference_t;

// A geodesic from a position along an azimuth for a distance: the position and azimuth reached, and the first vertex
// ahead, with its distance and whether it comes before the end
typedef struct geodesic_reference_t {
    const char *name;
    double fromLatitude;
    double fromLongitude;
    double course;
    double distance;
    double toLatitude;
    double toLongitude;
    double finalCourse;
    double vertexLatitude;
    double vertexLongitude;
    double vertexDistance;
    bool vertexOnLeg;
} geodesic_reference_t;

extern const rhumb_inverse_reference_t RHUMB_INVERSE_REFERENCES[];
extern const size_t RHUMB_INVERSE_REFERENCE_COUNT;
extern const rhumb_direct_reference_t RHUMB_DIRECT_REFERENCES[];
extern const size_t RHUMB_DIRECT_REFERENCE_COUNT;
extern const geodesic_reference_t GEODESIC_REFERENCES[];
extern const size_t GEODESIC_REFERENCE_COUNT;

#endif //NAVIPUTER_GEODESY_TEST_H
