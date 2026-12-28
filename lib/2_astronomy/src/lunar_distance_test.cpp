#include "stars_test.h"
#include "lunar_distance.h"
#include "stars_calc.h"
#include <self_test.h>
#include <geodesy.h>
#include <angles.h>
#include <logging.h>
#include <records.h>
#include <string.h>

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

// What the pairs' callback saw: how often it was called, and whether the count it was given never fell
typedef struct pairs_seen_t {
    uint32_t calls = 0;
    uint32_t last = 0;
    bool growing = true;
} pairs_seen_t;

static void pairs_kept(const lunar_pair_t *, const uint32_t count, void *context) {
    pairs_seen_t *seen = static_cast<pairs_seen_t *>(context);
    seen->growing = seen->growing && count >= seen->last && count > 0;
    seen->last = count;
    seen->calls++;
}

// The pairs at each reference's date, at its first place: in order, the fastest first, and each a good one; shown as
// they are found, the last showing what is given
static void test_lunar_pairs(self_test_t *test) {
    lunar_pair_t pairs[12];
    uint32_t total = 0;
    bool shown = true;

    for (size_t i = 0; i < LUNAR_REFERENCE_COUNT; i++) {
        const lunar_reference_t &reference = LUNAR_REFERENCES[i];
        // One place a date: a listing takes some 8 s on the device, and the dates hold the Moon either side of the Sun
        const bool firstOfDate = i == 0 || reference_date(reference) != reference_date(LUNAR_REFERENCES[i - 1]);

        if (!firstOfDate) {
            continue;
        }

        const position_coords position = position_at_lat_lon(reference.latitude, reference.longitude);
        pairs_seen_t seen;
        const uint32_t count = list_lunar_pairs(reference_date(reference), position, pairs, 12, pairs_kept, &seen);
        shown = shown && seen.growing && seen.last == count && (count == 0 || seen.calls >= count);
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
    check_true(test, "lunar pairs: shown as they are found, the last as given", shown);
}

// The lunar plan in the self test's working files: made, pairs put in and read back after it is closed, one taken out
static void wrap_test_lunar_plan(self_test_t *test) {
    plan_situation_t situation;
    situation.known = true;
    situation.time = test_timepoint({ 2027, 1, 14, 19, 0, 0 });
    situation.place = PLAN_PLACE_ORIGIN;
    strncpy(situation.placeName.buffer, "ORIGIN", FILE_STRING_LENGTH);
    situation.position = position_at_lat_lon(41.2, 1.8);

    lunar_pair_t first;
    first.body = STAR(4);
    first.at.farLimb = true;
    first.at.distance = 1.25;
    first.rate = 1.2e-4;
    lunar_pair_t second = first;
    second.body = SOLAR_SUN;
    second.at.farLimb = false;
    lunar_pair_t read;

    check_true(test, "lunar plan: made for a time and place, two pairs put in",
               lunarPlan.create(situation) && lunarPlan.add(first) && lunarPlan.add(second));
    lunarPlan.end();

    const bool opened = lunarPlan.begin();
    check_true(test, "lunar plan: read back, the pairs and the place as written",
               opened && lunarPlan.count() == 2 && lunarPlan.get(0, &read) && read.body == STAR(4) &&
               read.at.farLimb && read.at.distance == 1.25 && read.rate == 1.2e-4 && lunarPlan.holds(SOLAR_SUN) &&
               lunarPlan.situation().position.latitude == 41.2 && lunarPlan.situation().time.hour == 19);
    check_true(test, "lunar plan: the first taken out, the second moved up",
               lunarPlan.remove(STAR(4)) && lunarPlan.count() == 1 && lunarPlan.get(0, &read) &&
               read.body == SOLAR_SUN && !lunarPlan.holds(STAR(4)));
    check_true(test, "lunar plan: cleared, none left", lunarPlan.clear() && !lunarPlan.begin());
}

static void test_lunar_plan(self_test_t *test) {
    const bool switched = use_self_test_files(true);

    if (!check_true(test, "lunar plan: the self test's working files in use", switched)) {
        return;
    }

    wrap_test_lunar_plan(test);
    lunarPlan.clear();
    use_self_test_files(false);
}

/*
 * The clock's face, facing the Moon: a body straight above it 12, to its right 3, below 6, to its left 9; to the right
 * is clockwise seen from above, the azimuth growing. The Moon in the south, then in the north: right is west, then
 * east. Overhead it has no up
 */
static Vector3D horizon_direction(const double azimuth, const double altitude) {
    const double a = deg2rad(azimuth);
    const double h = deg2rad(altitude);
    return { cos(h) * sin(a), cos(h) * cos(a), sin(h) };
}

static void test_lunar_clock(self_test_t *test) {
    const Vector3D south = horizon_direction(180, 30);
    const Vector3D north = horizon_direction(0, 30);
    check_true(test, "Lunar clock: above the Moon, 12",
               clock_hour(sky_clock_angle(south, horizon_direction(180, 60))) == 12);
    check_true(test, "Lunar clock: below it, 6",
               clock_hour(sky_clock_angle(south, horizon_direction(180, 10))) == 6);
    check_true(test, "Lunar clock: to the west of a Moon in the south, 3",
               clock_hour(sky_clock_angle(south, horizon_direction(190, 30))) == 3);
    check_true(test, "Lunar clock: to the east of a Moon in the south, 9",
               clock_hour(sky_clock_angle(south, horizon_direction(170, 30))) == 9);
    check_true(test, "Lunar clock: to the east of a Moon in the north, 3",
               clock_hour(sky_clock_angle(north, horizon_direction(10, 30))) == 3);
    const uint8_t upRight = clock_hour(sky_clock_angle(south, horizon_direction(200, 50)));
    check_true(test, "Lunar clock: up and to the right, 1 or 2", upRight == 1 || upRight == 2);
    check_true(test, "Lunar clock: overhead, no up, 0", sky_clock_angle({ 0, 0, 1 }, south) == 0);
    check_true(test, "Lunar clock: the hours, 11.6 o'clock is 12, 0.5 is 1",
               clock_hour(deg2rad(348)) == 12 && clock_hour(deg2rad(15.1)) == 1);
}

void test_lunar_distances(self_test_t *test) {
    test_lunar_clock(test);
    test_lunar_references(test);
    test_lunar_times(test);
    test_lunar_pairs(test);
    test_lunar_plan(test);
}
