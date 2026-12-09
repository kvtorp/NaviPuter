#include "stars_test.h"
#include "observation_plan.h"
#include <self_test.h>
#include <records.h>
#include <geodesy.h>
#include <angles.h>
#include <logging.h>
#include <math.h>
#include <string.h>

/*
 * The observation plan in the self test's working files: made for a time and place, its bodies placed there and then
 * against Skyfield (tools/test_sights, Canopus off Mauritius 2030-02-20 22:06 UTC, at 19S 57E, height of eye 0), read
 * back after it is closed; made again without a time and place, its bodies unplaced; and cleared
 */

// Degrees, by Skyfield from DE440 and Hipparcos: the sextant altitude at 24 C and 1010 hPa, the geometric one, and
// the azimuth. The device's refraction differs a little from Skyfield's
static constexpr double CANOPUS_ALTITUDE = 19.1088;
static constexpr double CANOPUS_AZIMUTH = 219.5243;
static constexpr double POLARIS_GEOMETRIC_ALTITUDE = -19.3990;
static constexpr double ALTITUDE_TOLERANCE = 0.01;
static constexpr double AZIMUTH_TOLERANCE = 0.01;

static uint8_t star_named(const char *name) {
    for (size_t n = 0; n < REFERENCE_STAR_COUNT; n++) {
        if (strcmp(REFERENCE_STAR_NAMES[n], name) == 0) {
            return STAR(n);
        }
    }

    return STAR_INVALID;
}

static plan_situation_t off_mauritius() {
    plan_situation_t situation;
    situation.known = true;
    situation.time = test_timepoint({ 2030, 2, 20, 22, 6, 0 });
    situation.place = PLAN_PLACE_ORIGIN;
    strncpy(situation.placeName.buffer, "ORIGIN", FILE_STRING_LENGTH);
    situation.position = position_at_lat_lon(-19.0, 57.0);
    return situation;
}

static void wrap_test_plan(self_test_t *test) {
    const uint8_t canopus = star_named("Canopus");
    const uint8_t polaris = star_named("Polaris");
    planned_body_t added;
    planned_body_t read;

    check_true(test, "observation plan: made for a time and place", observationPlan.create(off_mauritius()));
    check_true(test, "observation plan: Canopus added, placed",
               observationPlan.add(canopus, 0, &added) && added.placed);
    check_near(test, "observation plan: Canopus's altitude, as the sextant reads it", rad2deg(added.altitude),
               CANOPUS_ALTITUDE, ALTITUDE_TOLERANCE, " degrees");
    check_near(test, "observation plan: Canopus's azimuth", rad2deg(added.azimuth), CANOPUS_AZIMUTH, AZIMUTH_TOLERANCE,
               " degrees");
    check_true(test, "observation plan: Polaris added, placed", observationPlan.add(polaris, 0, &added) &&
               added.placed);
    check_near(test, "observation plan: Polaris below the horizon, its geometric altitude", rad2deg(added.altitude),
               POLARIS_GEOMETRIC_ALTITUDE, ALTITUDE_TOLERANCE, " degrees");
    observationPlan.end();

    // Read back: the situation from the header, the bodies from their lines
    const bool opened = observationPlan.begin();
    const plan_situation_t &situation = observationPlan.situation();
    check_true(test, "observation plan: read back, its time and place",
               opened && situation.known && situation.time.year == 2030 && situation.time.minute == 6 &&
               situation.place == PLAN_PLACE_ORIGIN && strcmp(situation.placeName.buffer, "ORIGIN") == 0 &&
               situation.position.latitude == -19.0 && situation.position.location.x != 0);
    check_true(test, "observation plan: read back, two bodies in order",
               observationPlan.count() == 2 && observationPlan.get(0, &read) && read.body == canopus && read.placed &&
               fabs(rad2deg(read.altitude) - CANOPUS_ALTITUDE) < ALTITUDE_TOLERANCE &&
               observationPlan.get(1, &read) && read.body == polaris && !observationPlan.get(2, &read));
    observationPlan.end();

    // Without a time and place: the bodies only, none placed
    check_true(test, "observation plan: made again without a time and place, replacing the first",
               observationPlan.create(plan_situation_t()) && observationPlan.count() == 0 &&
               !observationPlan.situation().known);
    check_true(test, "observation plan: without them, a body added unplaced",
               observationPlan.add(canopus, 0, &added) && !added.placed && observationPlan.get(0, &read) &&
               read.body == canopus && !read.placed);
    observationPlan.end();

    check_true(test, "observation plan: cleared, none to open",
               observationPlan.clear() && !observationPlan.begin());
}

void test_observation_plan(self_test_t *test) {
    const bool switched = use_self_test_files(true);

    if (!check_true(test, "observation plan: the self test's working files in use", switched)) {
        return;
    }

    wrap_test_plan(test);
    observationPlan.clear();
    use_self_test_files(false);
}
