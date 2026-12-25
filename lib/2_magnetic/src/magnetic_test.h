//
// The self test of the magnetic model: the field against NOAA's test values, the zones, and a newer model taking the
// place of an older one in the copies
//

#ifndef NAVIPUTER_MAGNETIC_TEST_H
#define NAVIPUTER_MAGNETIC_TEST_H
#include <stddef.h>

struct self_test_t;

// NOAA's test values of the World Magnetic Model (magnetic_references_test.cpp, tools/make_test_references.py)
typedef struct magnetic_reference_t {
    double year;            // decimal
    double height;          // km above the ellipsoid
    double latitude;        // degrees, geodetic
    double longitude;
    double declination;     // degrees, as printed, to 0.01
    double north;           // nT, X Y Z
    double east;
    double down;
} magnetic_reference_t;

extern const magnetic_reference_t MAGNETIC_REFERENCES[];
extern const size_t MAGNETIC_REFERENCE_COUNT;

void test_magnetic(self_test_t *test);

#endif //NAVIPUTER_MAGNETIC_TEST_H
