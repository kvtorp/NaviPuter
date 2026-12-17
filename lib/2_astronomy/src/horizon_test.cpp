#include "stars_test.h"
#include "stars_calc.h"
#include "stars_horizon.h"
#include <self_test.h>
#include <geodesy.h>
#include <vector.h>
#include <logging.h>
#include <string.h>

// Arcseconds, as the almanac: the earth's rotation and the observer's place add nothing that should show
// The moon included: its light time is from the observer, see step 8, which takes it from 0.23" to 0.005"
static constexpr double HORIZON_TOLERANCE = 0.1;

// nm. A sight made for a place and reduced there again: the inverse refraction is iterated to well below this
static constexpr double ROUND_TRIP_TOLERANCE = 0.002;
// Degrees
static constexpr double ROUND_TRIP_AZIMUTH_TOLERANCE = 1e-6;

// The made-up sights: a height of eye, and an index error, so that steps 2 and 3 are not idle
static constexpr double HEIGHT_OF_EYE = 3.0;                    // m
static constexpr double INDEX_COMPENSATION = 0.8 / 60 * DEG_TO_RAD;

// Above the horizon, where the refraction is known well, and short of the zenith, where the azimuth is not
static constexpr double LOWEST_ALTITUDE = 5 * DEG_TO_RAD;
static constexpr double HIGHEST_ALTITUDE = 85 * DEG_TO_RAD;

// The direction of an azimuth and altitude, radians, in the horizon: east, north, up
static Vector3D horizon_direction(const double azimuth, const double altitude) {
    return { .x = cos(altitude) * sin(azimuth), .y = cos(altitude) * cos(azimuth), .z = sin(altitude) };
}

static void test_horizon_references(self_test_t *test) {
    char name[96];

    for (size_t i = 0; i < HORIZON_REFERENCE_COUNT; i++) {
        const horizon_reference_t &reference = HORIZON_REFERENCES[i];
        char described[64];
        test_describe(described, sizeof(described), reference.body, reference.time);
        snprintf(name, sizeof(name), "azimuth and altitude, %s, %s", described, reference.place);

        const bool computed = test_compute_almanac(test_timepoint(reference.time), reference.body, &testAlmanac);
        horizon_position_t position;
        const Vector3D location = position_at_lat_lon(reference.latitude, reference.longitude).location;
        const bool placed = computed && compute_horizon_position(&testAlmanac, location, 0, &position);

        if (!placed) {
            check_true(test, name, false);
            continue;
        }

        const Vector3D actual = horizon_direction(position.azimuth, position.geometricAltitude);
        const Vector3D expected = horizon_direction(reference.azimuth * DEG_TO_RAD, reference.altitude * DEG_TO_RAD);
        const double separation = test_separation(actual, expected) / ARCSECONDS_TO_RADIANS;

        check_near(test, name, separation, 0, HORIZON_TOLERANCE, "\"");
    }
}

// The body of a star by its name in the references; STAR_INVALID if there is none
static uint8_t star_body(const char *name) {
    for (size_t i = 0; i < REFERENCE_STAR_COUNT; i++) {
        if (strcmp(REFERENCE_STAR_NAMES[i], name) == 0) {
            return STAR(i);
        }
    }

    return STAR_INVALID;
}

/*
 * What a sextant reads for the limb of a body, at its geometric altitude about the geodetic horizon: the limb's
 * apparent altitude is its geometric altitude raised by the refraction at that apparent altitude, found by iterating
 * as stars_horizon.cpp does, then the dip is added and the index compensation taken off
 */
static double sextant_reading(const horizon_position_t &position, const double angularRadius, const limb_t limb) {
    const double limbAltitude = position.geometricAltitude + limb * angularRadius;
    double apparent = limbAltitude;

    for (int i = 0; i < 10; i++) {
        apparent = limbAltitude + refraction_at_apparent_altitude(apparent);
    }

    return apparent + position.dip - INDEX_COMPENSATION;
}

typedef enum { ROUND_TRIP_PASSED, ROUND_TRIP_FAILED, ROUND_TRIP_NOT_VISIBLE } round_trip_t;

static round_trip_t round_trip(self_test_t *test, const char *name, const timepoint_t &time, const uint8_t body,
                               const limb_t limb, const Vector3D &location) {
    char check[128];

    const bool computed = test_compute_almanac(time, body, &testAlmanac);
    horizon_position_t position;
    const bool placed = computed && compute_horizon_position(&testAlmanac, location, HEIGHT_OF_EYE, &position);

    if (!placed) {
        snprintf(check, sizeof(check), "round trip, %s: horizon position", name);
        check_true(test, check, false);
        return ROUND_TRIP_FAILED;
    }

    if (position.geometricAltitude < LOWEST_ALTITUDE || position.geometricAltitude > HIGHEST_ALTITUDE) {
        return ROUND_TRIP_NOT_VISIBLE;
    }

    const double reading = sextant_reading(position, testAlmanac.step8.angularRadius, limb);

    const std::unique_ptr<observation_t> held = test_observation();

    if (!held) {
        check_true(test, "memory for an observation", false);
        return ROUND_TRIP_FAILED;
    }

    observation_t &observation = *held;
    step0_set_measurements(&observation, body, time, reading, limb, INDEX_COMPENSATION, HEIGHT_OF_EYE);

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    // Twice, as the fix iterates: the first takes the azimuth from the geocentric reduction
    const bool reduced = observation.state == observation_t::COMPLETE &&
                         reduce_at_location(&observation, location) &&
                         reduce_at_location(&observation, location);

    if (!reduced) {
        LOG_ERROR("ER1002", "Self test: the made-up sight of %s could not be reduced", name);
        snprintf(check, sizeof(check), "round trip, %s: reduction", name);
        check_true(test, check, false);
        return ROUND_TRIP_FAILED;
    }

    const double computedZenithAngle = test_separation(location, observation.step8.groundLocation);
    const double intercept = (computedZenithAngle - observation.step7.zenithAngle) / RADIANS_PER_NM;
    const double azimuth = observation.step1.almanac.step0.trueAzimuth;

    snprintf(check, sizeof(check), "round trip intercept, %s, altitude %.1f", name,
             position.geometricAltitude * RAD_TO_DEG);
    const bool interceptPassed = check_near(test, check, intercept, 0, ROUND_TRIP_TOLERANCE, " nm");
    snprintf(check, sizeof(check), "round trip azimuth, %s", name);
    const bool azimuthPassed =
        check_angle(test, check, azimuth * RAD_TO_DEG, position.azimuth * RAD_TO_DEG, ROUND_TRIP_AZIMUTH_TOLERANCE);

    return interceptPassed && azimuthPassed ? ROUND_TRIP_PASSED : ROUND_TRIP_FAILED;
}

static void test_round_trips(self_test_t *test) {
    struct {
        const char *place;
        double latitude;
        double longitude;
    } const PLACES[] = {
        { "Copenhagen", 55.6761, 12.5683 },
        { "Cape Town", -33.9249, 18.4241 },
        { "Honolulu", 21.3069, -157.8583 },
        { "Greenland Sea", 72.0, -10.0 },
    };

    struct {
        const char *what;
        uint8_t body;
        limb_t limb;
    } const SIGHTS[] = {
        { "Sun lower limb", SOLAR_SUN, LIMB_LOWER },
        { "Moon lower limb", SOLAR_MOON, LIMB_LOWER },
        { "Moon upper limb", SOLAR_MOON, LIMB_UPPER },
        { "Venus", SOLAR_VENUS, LIMB_CENTER },
        { "Jupiter", SOLAR_JUPITER, LIMB_CENTER },
        { "Sirius", star_body("Sirius"), LIMB_CENTER },
        { "Arcturus", star_body("Arcturus"), LIMB_CENTER },
        { "Polaris", star_body("Polaris"), LIMB_CENTER },
        { "Canopus", star_body("Canopus"), LIMB_CENTER },
    };

    const reference_time_t TIMES[] = {
        { 2026, 9, 13, 22, 0, 0 },
        { 2027, 3, 21, 6, 30, 0 },
        { 2031, 12, 1, 18, 15, 0 },
    };

    uint32_t made = 0;
    uint32_t notVisible = 0;
    char name[96];

    for (const auto &time : TIMES) {
        for (const auto &place : PLACES) {
            const Vector3D location = position_at_lat_lon(place.latitude, place.longitude).location;

            for (const auto &sight : SIGHTS) {
                snprintf(name, sizeof(name), "%s %04u-%02u-%02u %02u:%02u, %s", sight.what, (unsigned) time.year,
                         (unsigned) time.month, (unsigned) time.day, (unsigned) time.hour, (unsigned) time.minute,
                         place.place);

                const round_trip_t outcome =
                    round_trip(test, name, test_timepoint(time), sight.body, sight.limb, location);

                made += outcome != ROUND_TRIP_NOT_VISIBLE ? 1 : 0;
                notVisible += outcome == ROUND_TRIP_NOT_VISIBLE ? 1 : 0;
            }
        }
    }

    test_note(test, "%lu round trips made, %lu sights left out below 5 or above 85 degrees", (unsigned long) made,
              (unsigned long) notVisible);
    check_at_least(test, "round trips made", made, 30, "");
}

void test_horizon(self_test_t *test) {
    test_horizon_references(test);
    test_round_trips(test);
}
