//
// The self test of the astronomy: the files on the card, the almanac and the horizon against references computed
// independently, the sight reduction run both ways, and fixes from sights made up for a known position. Test code
// lives with what it tests, see info/layering.md; the screen that runs it is in device_ui.h
//

#ifndef NAVIPUTER_STARS_TEST_H
#define NAVIPUTER_STARS_TEST_H

#include <stars_types.h>
#include <stddef.h>
#include <memory>

struct self_test_t;

// Every file read through, every copy of the data files on its own, and the names of the bodies in the catalogues
void test_files(self_test_t *test);

// The body index rebuilt from the catalogues in the self test's folder: when missing, with a damaged header, and with a
// damaged vertex 0. Each time every line must be sound, the index complete, and every body found by its name
void test_body_index_rebuild(self_test_t *test);

// Reading from the copies: test copies of the star catalogue, made in the self test's folder, damaged one after the
// other: a record, a missing copy, headers. Every star must still be read by its name until one is in no copy, and
// then only that star is lost. The navigator's copies are not touched
void test_data_copies(self_test_t *test);

// Records sound and at their own index, but in the wrong place, in a small planet file made in the self test's folder:
// a day holding the series of another day, which the joins find, and a day beyond its bound, which reading refuses
void test_misplaced_records(self_test_t *test);
void test_record_positions(self_test_t *test);

// File check and file repair on test copies of every data file, the flash set over another span than the card's:
// a record damaged, a copy missing, a header damaged, a copy cut short, a flash record, a header copy. Every one must
// be found, marked, repaired, and the copies afterwards the same byte for byte as they were made
void test_file_repair(self_test_t *test);

// The apparent geocentric place of the sun, moon, planets and stars against the references
void test_almanac(self_test_t *test);

// The geometric azimuth and altitude against the references, and sights made with compute_horizon_position reduced
// again at the same place, where they must give no intercept
void test_horizon(self_test_t *test);

// Stationary and running fixes from sights made up for a known position and track, in the self test's own working
// files: the navigator's observations and results are not touched
void test_fixes(self_test_t *test);

// The observation plan in the self test's working files: made for a time and place, its bodies placed against Skyfield,
// read back; made without them, its bodies unplaced; cleared
void test_observation_plan(self_test_t *test);

// The day's almanac, rising, setting, meridian passage, twilights and phase, against Skyfield: a day at Sitges, polar
// night and midnight sun at Tromso, light nights at Tisvildeleje, and Auckland, whose day spans two dates in UTC
void test_day_almanac(self_test_t *test);

// Lunar distances against Skyfield's places, the outlines refracted: the distance, its limb, the time solved for from
// it, and the good pairs
void test_lunar_distances(self_test_t *test);

// The twilight sky's frame, the Moon's path and the twilights' timing against the ring's geometry
void test_twilight_sky(self_test_t *test);

// The eclipses of Jupiter's moons against the IMCCE's, found by date, in order
void test_eclipses(self_test_t *test);

// Their copies: the flash set's given a span of its own, and repaired from the card's. For test_file_repair, with the
// self test's data copies in use
void test_eclipse_copies(self_test_t *test);


/*
 * The references, in stars_references_test.cpp, made by tools/make_test_references.py with Skyfield from JPL DE440
 * and the Hipparcos catalogue
 */
typedef struct reference_time_t {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
} reference_time_t;

// Apparent geocentric place, ICRS axes
typedef struct almanac_reference_t {
    reference_time_t time;  // UTC
    uint8_t body;
    double rightAscension;  // Hours
    double declination;     // Degrees
} almanac_reference_t;

// Geometric azimuth and altitude, no refraction, for an observer at sea level on the ellipsoid
typedef struct horizon_reference_t {
    reference_time_t time;  // UTC
    uint8_t body;
    const char *place;
    double latitude;        // Degrees
    double longitude;       // Degrees
    double azimuth;         // Degrees, true
    double altitude;        // Degrees
} horizon_reference_t;

// A lunar distance as the sextant reads it, for an observer at sea level on the ellipsoid
typedef struct lunar_reference_t {
    reference_time_t time;  // UTC
    uint8_t body;
    const char *place;
    double latitude;        // Degrees
    double longitude;       // Degrees
    double distance;        // Degrees, to the Moon's bright limb, from the body or the Sun's near limb
    double centreDistance;  // Degrees, between the refracted centres
    bool farLimb;
} lunar_reference_t;

// For the tests, in stars_test.cpp: the timepoint of a reference time
timepoint_t test_timepoint(const reference_time_t &time);

// A complete almanac of a body for the earth's centre. False if it could not be computed
bool test_compute_almanac(const timepoint_t &time, uint8_t body, almanac_t *almanac);

// The angle between two directions, radians, precise at small angles too
double test_separation(const Vector3D &a, const Vector3D &b);

// The body's name and the time, to name a check
void test_describe(char *text, size_t size, uint8_t body, const reference_time_t &time);

// One almanac for all the tests, used in turn: it is large, and kept off the stack
extern almanac_t testAlmanac;

// An observation for a test, on the heap while the test holds it: some 1.3 KB, kept off the stack and out of the static
// RAM, whose margin the indexes built in memory need (ram_files.h). Empty, and logged, when the heap has no room
std::unique_ptr<observation_t> test_observation();

// The stars of the catalogue, in order: star n is body STAR(n)
extern const char *const REFERENCE_STAR_NAMES[];
extern const size_t REFERENCE_STAR_COUNT;
extern const almanac_reference_t ALMANAC_REFERENCES[];
extern const size_t ALMANAC_REFERENCE_COUNT;
extern const horizon_reference_t HORIZON_REFERENCES[];
extern const size_t HORIZON_REFERENCE_COUNT;
extern const lunar_reference_t LUNAR_REFERENCES[];
extern const size_t LUNAR_REFERENCE_COUNT;

#endif //NAVIPUTER_STARS_TEST_H
