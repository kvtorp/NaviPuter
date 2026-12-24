#include "stars_test.h"
#include "lunar_distance.h"
#include "stars_calc.h"
#include <self_test.h>
#include <geodesy.h>
#include <logging.h>

// Arcseconds: the places agree to some 0.01" (the Horizon suite), the outline's contact is found to far less
static constexpr double LUNAR_TOLERANCE = 0.2;

// Seconds: the time found is at whole seconds, and 0.2" is worth some 0.4 s
static constexpr double TIME_TOLERANCE = 1;

// The watch is set off by this, seconds, and the time must still be found
static constexpr double WATCH_OFF = 7 * 60;

// Arcminutes an hour: the Moon moves against the stars by 41' an hour at the most, at perigee
static constexpr double FASTEST_RATE = 45;

static constexpr double ARCMINUTES_AN_HOUR = 180 / M_PI * 60 * 3600;

// A pair refused as too slow at the watch's time may be a little faster at the reference's, minutes away
static constexpr double SLOW_MARGIN = 1.2;

static double reference_date(const lunar_reference_t &reference) {
    timepoint_t timepoint = test_timepoint(reference.time);
    compute_julian_date(&timepoint);
    return timepoint.julianDate;
}

// Each reference as the device predicts it, with its limb, and the dark limb's margin the bright one's turned over
static void test_lunar_references(self_test_t *test) {
    char name[112];

    for (size_t i = 0; i < LUNAR_REFERENCE_COUNT; i++) {
        const lunar_reference_t &reference = LUNAR_REFERENCES[i];
        char described[64];
        test_describe(described, sizeof(described), reference.body, reference.time);

        const Vector3D location = position_at_lat_lon(reference.latitude, reference.longitude).location;
        lunar_distance_t bright;
        lunar_distance_t dark;
        const bool found = lunar_distance_at(reference.body, reference_date(reference), location, LUNAR_LIMB_BRIGHT,
                                             &bright);
        const bool darkFound = found && lunar_distance_at(reference.body, reference_date(reference), location,
                                                          bright.farLimb ? LUNAR_LIMB_NEAR : LUNAR_LIMB_FAR, &dark);

        snprintf(name, sizeof(name), "lunar distance, %s, %s", described, reference.place);

        if (!darkFound) {
            check_true(test, name, false);
            continue;
        }

        check_near(test, name, (bright.distance * RAD_TO_DEG - reference.distance) * 3600, 0, LUNAR_TOLERANCE, "\"");

        snprintf(name, sizeof(name), "lunar distance, %s, %s: the %s limb", described, reference.place,
                 reference.farLimb ? "far" : "near");
        check_true(test, name, bright.farLimb == reference.farLimb);

        snprintf(name, sizeof(name), "lunar distance, %s, %s: centres", described, reference.place);
        check_near(test, name, (bright.centreDistance * RAD_TO_DEG - reference.centreDistance) * 3600, 0,
                   LUNAR_TOLERANCE, "\"");

        // The Sun's own limb faces the Moon's lit one; of any other, the limb held dark is off the lit half
        snprintf(name, sizeof(name), "lunar distance, %s, %s: the bright limb lit, the other not", described,
                 reference.place);
        check_true(test, name, reference.body == SOLAR_SUN ? bright.hornMargin > 0 :
                               bright.hornMargin >= 0 && fabs(dark.hornMargin + bright.hornMargin) < 1e-9);
    }
}

// The rate of the distance at a reference, radians a second, over two minutes; NAN if not placed
static double rate_at(const lunar_reference_t &reference) {
    const Vector3D location = position_at_lat_lon(reference.latitude, reference.longitude).location;
    const lunar_limb_t limb = reference.farLimb ? LUNAR_LIMB_FAR : LUNAR_LIMB_NEAR;
    lunar_distance_t before;
    lunar_distance_t after;
    const bool found = lunar_distance_at(reference.body, reference_date(reference) - 60.0 / 86400, location, limb,
                                         &before) &&
                       lunar_distance_at(reference.body, reference_date(reference) + 60.0 / 86400, location, limb,
                                         &after);

    return found ? (after.distance - before.distance) / 120 : NAN;
}

// The time solved for from each reference's distance, the watch some minutes off either way
static void test_lunar_times(self_test_t *test) {
    char name[112];

    for (size_t i = 0; i < LUNAR_REFERENCE_COUNT; i++) {
        const lunar_reference_t &reference = LUNAR_REFERENCES[i];
        char described[64];
        test_describe(described, sizeof(described), reference.body, reference.time);

        const position_coords position = position_at_lat_lon(reference.latitude, reference.longitude);
        const double watch = reference_date(reference) + (i % 2 == 0 ? WATCH_OFF : -WATCH_OFF) / 86400;
        lunar_time_t found;
        const bool solved = lunar_time(reference.body, reference.distance * DEG_TO_RAD, watch, position, &found);

        snprintf(name, sizeof(name), "lunar time, %s, %s", described, reference.place);

        // A body across the Moon's path is refused, rightly if its distance does change that slowly
        if (!solved && found.outcome == lunar_time_t::TOO_SLOW) {
            snprintf(name, sizeof(name), "lunar time, %s, %s: refused as too slow", described, reference.place);
            check_at_most(test, name, fabs(rate_at(reference)) * ARCMINUTES_AN_HOUR,
                          SLOW_MARGIN * LUNAR_SLOWEST_RATE * ARCMINUTES_AN_HOUR, "'/h");
            continue;
        }

        if (!solved) {
            LOG_STATUS("Lunar time: outcome %u", (unsigned) found.outcome);
            check_true(test, name, false);
            continue;
        }

        check_near(test, name, (found.julianDate - reference_date(reference)) * 86400, 0, TIME_TOLERANCE, " s");

        snprintf(name, sizeof(name), "lunar time, %s, %s: the rate", described, reference.place);
        check_at_most(test, name, fabs(found.rate) * ARCMINUTES_AN_HOUR, FASTEST_RATE, "'/h");
    }
}

// The pairs at each reference's date, at its first place: in order, the fastest first, and each a good one
static void test_lunar_pairs(self_test_t *test) {
    lunar_pair_t pairs[12];
    uint32_t total = 0;

    for (size_t i = 0; i < LUNAR_REFERENCE_COUNT; i++) {
        const lunar_reference_t &reference = LUNAR_REFERENCES[i];
        // One place a date: a listing takes some 8 s on the device, and the dates hold the Moon either side of the Sun
        const bool firstOfDate = i == 0 || reference_date(reference) != reference_date(LUNAR_REFERENCES[i - 1]);

        if (!firstOfDate) {
            continue;
        }

        const position_coords position = position_at_lat_lon(reference.latitude, reference.longitude);
        const uint32_t count = list_lunar_pairs(reference_date(reference), position, pairs, 12);
        bool good = true;

        for (uint32_t n = 0; n < count; n++) {
            const lunar_pair_t &pair = pairs[n];
            const bool inOrder = n == 0 || fabs(pairs[n - 1].rate) >= fabs(pair.rate);

            good = good && inOrder && pair.at.centreDistance >= LUNAR_PAIR_NEAREST &&
                   pair.at.centreDistance <= LUNAR_PAIR_FARTHEST && pair.at.hornMargin >= LUNAR_PAIR_HORN_MARGIN &&
                   pair.at.bodyAltitude >= LUNAR_PAIR_LOWEST && pair.at.moonAltitude >= LUNAR_PAIR_LOWEST;
        }

        char name[96];
        char described[64];
        test_describe(described, sizeof(described), SOLAR_MOON, reference.time);
        snprintf(name, sizeof(name), "lunar pairs, %s, %s: %lu, the fastest first, each good", described,
                 reference.place, (unsigned long) count);
        check_true(test, name, good);
        total += count;
    }

    check_true(test, "lunar pairs: some found", total > 0);
}

void test_lunar_distances(self_test_t *test) {
    test_lunar_references(test);
    test_lunar_times(test);
    test_lunar_pairs(test);
}
