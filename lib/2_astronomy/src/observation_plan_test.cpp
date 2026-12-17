#include "stars_test.h"
#include "observation_plan.h"
#include <self_test.h>
#include <records.h>
#include <geodesy.h>
#include <angles.h>
#include <logging.h>
#include <math.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <memory>
#include <new>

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

    // Taken out: Canopus twice more, then every Canopus out, Polaris moved up to the first place and read there
    observationPlan.add(canopus, 0, &added);
    observationPlan.add(polaris, 0, &added);
    observationPlan.add(canopus, 0, &added);
    check_true(test, "observation plan: every Canopus taken out, the others moved up in order",
               observationPlan.remove(canopus) && observationPlan.count() == 2 && observationPlan.get(0, &read) &&
               read.body == polaris && observationPlan.get(1, &read) && read.body == polaris &&
               !observationPlan.get(2, &read));
    observationPlan.end();
    check_true(test, "observation plan: after taking out, read back sound",
               observationPlan.begin() && observationPlan.count() == 2 && observationPlan.get(0, &read) &&
               read.body == polaris && observationPlan.get(1, &read) && read.body == polaris);
    observationPlan.end();

    // Without a time and place: the bodies only, none placed
    check_true(test, "observation plan: made again without a time and place, replacing the first",
               observationPlan.create(plan_situation_t()) && observationPlan.count() == 0 &&
               !observationPlan.situation().known);
    check_true(test, "observation plan: without them, a body added unplaced",
               observationPlan.add(canopus, 0, &added) && !added.placed && observationPlan.get(0, &read) &&
               read.body == canopus && !read.placed);
    observationPlan.end();

    // A header damaged for good: not sound read again either, the plan is deleted
    const int damaged = open(working_path(OBSERVATION_PLAN), O_RDWR);
    const uint8_t garbage[4] = { 0xA5, 0x5A, 0xA5, 0x5A };
    const bool planted = damaged >= 0 && lseek(damaged, 4, SEEK_SET) == 4 &&
                         write(damaged, garbage, sizeof(garbage)) == (ssize_t) sizeof(garbage);

    if (damaged >= 0) {
        close(damaged);
    }

    check_true(test, "observation plan: a damaged header, read again, the plan deleted",
               planted && !observationPlan.begin() && !observationPlan.exists());
    observationPlan.end();

    check_true(test, "observation plan: cleared, none to open",
               observationPlan.clear() && !observationPlan.begin());
}

/*
 * The bodies above the horizon off Mauritius: some, each at 0 or more, in azimuth order; Canopus among them where
 * Skyfield has it, Polaris, far below, not
 */
static void test_sky(self_test_t *test) {
    // From the heap while the test runs, some 3 KB: kept off the stack, and out of the static RAM (ram_files.h)
    std::unique_ptr<planned_body_t[]> held(new (std::nothrow) planned_body_t[SKY_MAX_BODIES]);

    if (!check_true(test, "sky: memory for the test", held != nullptr)) {
        return;
    }

    planned_body_t *skyBodies = held.get();
    const uint8_t canopus = star_named("Canopus");
    const uint8_t polaris = star_named("Polaris");
    const uint32_t count = list_bodies_above_horizon(off_mauritius(), 0, skyBodies, SKY_MAX_BODIES);
    bool ordered = true;
    bool above = true;
    bool canopusPlaced = false;
    bool polarisFound = false;

    for (uint32_t n = 0; n < count; n++) {
        ordered = ordered && (n == 0 || skyBodies[n - 1].azimuth <= skyBodies[n].azimuth);
        above = above && skyBodies[n].altitude >= 0;
        polarisFound = polarisFound || skyBodies[n].body == polaris;
        canopusPlaced = canopusPlaced || (skyBodies[n].body == canopus &&
                        fabs(rad2deg(skyBodies[n].altitude) - CANOPUS_ALTITUDE) < ALTITUDE_TOLERANCE &&
                        fabs(rad2deg(skyBodies[n].azimuth) - CANOPUS_AZIMUTH) < AZIMUTH_TOLERANCE);
    }

    check_true(test, "sky: bodies above the horizon, by azimuth", count > 0 && ordered && above);
    check_true(test, "sky: Canopus where Skyfield has it, Polaris not there", canopusPlaced && !polarisFound);
    check_true(test, "sky: none without a time and place",
               list_bodies_above_horizon(plan_situation_t(), 0, skyBodies, SKY_MAX_BODIES) == 0);
    check_true(test, "sky: no more than room for",
               list_bodies_above_horizon(off_mauritius(), 0, skyBodies, 3) == (count < 3 ? count : 3));
}

// Canopus, J2000 (Hipparcos), for the background's directions
static constexpr float CANOPUS_RA_J2000 = 95.98796f;
static constexpr float CANOPUS_DEC_J2000 = -52.69566f;

// Within half a degree: thirty years of precession, a little refraction and the floats
static constexpr double BACKGROUND_TOLERANCE = 0.6;

static void count_piece(float altitude1, float azimuth1, float altitude2, float azimuth2, void *context) {
    uint32_t *counts = (uint32_t *) context;
    counts[0]++;
    counts[1] += altitude1 >= 0 && altitude2 >= 0 && azimuth1 >= 0 && azimuth1 < 2 * M_PI ? 0 : 1;
}

/*
 * The background: Canopus's catalogue direction off Mauritius where Skyfield sees it, within what the background
 * leaves out; the asterisms traced in pieces, every one above the horizon; none without a time and place
 */
static void test_background(self_test_t *test) {
    sky_orientation_t frame;
    float altitude = 0;
    float azimuth = 0;
    const bool made = make_sky_orientation(off_mauritius(), &frame);

    if (made) {
        sky_direction(frame, CANOPUS_RA_J2000, CANOPUS_DEC_J2000, &altitude, &azimuth);
    }

    check_true(test, "background: a frame for a time and place", made);
    check_near(test, "background: Canopus's altitude, geometric", rad2deg(altitude), CANOPUS_ALTITUDE,
               BACKGROUND_TOLERANCE, " degrees");
    check_near(test, "background: Canopus's azimuth", rad2deg(azimuth), CANOPUS_AZIMUTH, BACKGROUND_TOLERANCE,
               " degrees");

    uint32_t counts[2] = {};
    trace_asterisms(off_mauritius(), count_piece, counts);
    check_true(test, "background: the asterisms traced in pieces, all above the horizon", counts[0] > 0 &&
               counts[1] == 0);

    uint32_t none[2] = {};
    trace_asterisms(plan_situation_t(), count_piece, none);
    check_true(test, "background: none without a time and place", none[0] == 0 && !make_sky_orientation(plan_situation_t(),
               &frame));
}

void test_observation_plan(self_test_t *test) {
    test_sky(test);
    test_background(test);

    const bool switched = use_self_test_files(true);

    if (!check_true(test, "observation plan: the self test's working files in use", switched)) {
        return;
    }

    wrap_test_plan(test);
    observationPlan.clear();
    use_self_test_files(false);
}
