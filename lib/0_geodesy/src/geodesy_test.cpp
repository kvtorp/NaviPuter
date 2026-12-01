#include "geodesy_test.h"
#include "geodesy.h"
#include <self_test.h>
#include <vector.h>
#include <stdio.h>

// Tolerances. The rhumb lines are exact to well under a millimetre: 1e-5 nm is 2 cm, 1e-7 degrees 1 cm
static constexpr double ROUND_TRIP_DEGREES = 1e-9;
static constexpr double SURFACE_KM = 1e-9;
static constexpr double RHUMB_COURSE_DEGREES = 1e-6;
static constexpr double RHUMB_DISTANCE_NM = 1e-5;
static constexpr double RHUMB_POSITION_DEGREES = 1e-7;

static void test_positions(self_test_t *test) {
    struct {
        double latitude;
        double longitude;
    } const PLACES[] = {
        { 55.6761, 12.5683 },
        { -33.9249, 18.4241 },
        { 0, 180 },
        { 45, -179.999 },
        { 89.999, 45 },
        { -89.5, -120 },
    };

    char name[64];

    for (const auto &place : PLACES) {
        const position_coords there = position_at_lat_lon(place.latitude, place.longitude);
        const position_coords back = position_at_location(there.location);

        snprintf(name, sizeof(name), "latitude round trip at %.4f, %.4f", place.latitude, place.longitude);
        check_near(test, name, back.latitude, place.latitude, ROUND_TRIP_DEGREES, "°");
        snprintf(name, sizeof(name), "longitude round trip at %.4f, %.4f", place.latitude, place.longitude);
        check_angle(test, name, back.longitude, place.longitude, ROUND_TRIP_DEGREES);
    }

    check_near(test, "latitude of the north pole", position_at_location({ 0, 0, 1 }).latitude, 90, 1e-12, "°");

    // The axes of the ellipsoid
    check_near(test, "surface point on the equator", ellipsoid_surface_point({ 1, 0, 0 }).x, WGS84_EQUATORIAL_RADIUS,
               SURFACE_KM, " km");
    check_near(test, "surface point at the south pole", ellipsoid_surface_point({ 0, 0, -1 }).z, -WGS84_POLAR_RADIUS,
               SURFACE_KM, " km");

    // The normal of the ellipsoid at a geodetic latitude has that latitude
    const Vector3D normal = ellipsoid_normal(ellipsoid_surface_point(position_at_lat_lon(45, 0).location));
    check_near(test, "ellipsoid normal at 45N", atan2(normal.z, normal.x) * 180 / M_PI, 45, ROUND_TRIP_DEGREES, "°");

    check_near(test, "great circle of a quarter turn", great_circle_nm({ 1, 0, 0 }, { 0, 1, 0 }), 5400, 1e-9, " nm");
    const double tiny = 1e-8;
    check_near(test, "great circle of 1e-8 radians", great_circle_nm({ 1, 0, 0 }, { cos(tiny), sin(tiny), 0 }),
               tiny * NM_PER_RADIAN, 1e-15, " nm");

    check_near(test, "normalise_course(-10)", normalise_course(-10), 350, 1e-12, "°");
    check_near(test, "normalise_course(360)", normalise_course(360), 0, 1e-12, "°");
    check_near(test, "normalise_course(725)", normalise_course(725), 5, 1e-12, "°");

    Vector3D north = {};
    Vector3D east = {};
    check_true(test, "no horizon axes at the pole", !horizon_axes({ 0, 0, 1 }, &north, &east));
    const bool axes = horizon_axes({ 1, 0, 0 }, &north, &east);
    check_true(test, "horizon axes at 0, 0: north is z, east is y",
               axes && north.z > 1 - 1e-15 && east.y > 1 - 1e-15);
}

static void test_rhumb_lines(self_test_t *test) {
    char name[96];

    for (size_t i = 0; i < RHUMB_INVERSE_REFERENCE_COUNT; i++) {
        const rhumb_inverse_reference_t &r = RHUMB_INVERSE_REFERENCES[i];
        double course = 0;
        double distance = 0;
        loxodrome_course_distance(position_at_lat_lon(r.fromLatitude, r.fromLongitude),
                                  position_at_lat_lon(r.toLatitude, r.toLongitude), &course, &distance);

        snprintf(name, sizeof(name), "rhumb course, %s", r.name);
        check_angle(test, name, course, r.course, RHUMB_COURSE_DEGREES);
        snprintf(name, sizeof(name), "rhumb distance, %s", r.name);
        check_near(test, name, distance, r.distance, RHUMB_DISTANCE_NM, " nm");
    }

    for (size_t i = 0; i < RHUMB_DIRECT_REFERENCE_COUNT; i++) {
        const rhumb_direct_reference_t &r = RHUMB_DIRECT_REFERENCES[i];
        position_coords reached = {};
        const bool found =
            loxodrome_destination(position_at_lat_lon(r.fromLatitude, r.fromLongitude), r.course, r.distance, &reached);

        snprintf(name, sizeof(name), "rhumb destination found, %s", r.name);

        if (!check_true(test, name, found)) {
            continue;
        }

        snprintf(name, sizeof(name), "rhumb destination latitude, %s", r.name);
        check_near(test, name, reached.latitude, r.toLatitude, RHUMB_POSITION_DEGREES, "°");
        snprintf(name, sizeof(name), "rhumb destination longitude, %s", r.name);
        check_angle(test, name, reached.longitude, r.toLongitude, RHUMB_POSITION_DEGREES);
        snprintf(name, sizeof(name), "rhumb destination location agrees, %s", r.name);
        check_near(test, name, great_circle_nm(reached.location,
                                               position_at_lat_lon(reached.latitude, reached.longitude).location),
                   0, 1e-9, " nm");
    }

    // A rhumb line winds into the pole and ends there: 40 nm north from 89.5N is beyond it
    position_coords reached = {};
    check_true(test, "no rhumb destination beyond the pole",
               !loxodrome_destination(position_at_lat_lon(89.5, 0), 0, 40, &reached));
    check_true(test, "no rhumb destination from the pole",
               !loxodrome_destination(position_at_lat_lon(90, 0), 10, 1, &reached));
}

void test_geodesy(self_test_t *test) {
    test_positions(test);
    test_rhumb_lines(test);
}
