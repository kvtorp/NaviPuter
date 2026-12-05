#include "stars_test.h"
#include "stars_calc.h"
#include "stars_horizon.h"
#include "stars_fix.h"
#include "observation_files.h"
#include "result_log.h"
#include <self_test.h>
#include <records.h>
#include <persistence.h>
#include <geodesy.h>
#include <vector.h>
#include <logging.h>

/*
 * Fixes from sights made up for a known track: each sight is what a sextant would read for the observer's place at
 * its time, made by compute_horizon_position, entered as the observation wizard does, and the fix is calculated by
 * calculate_fix, all in the self test's own working files.
 */

// nm. The sights are exact; the fix iterates to 0.01 nm
static constexpr double FIX_TOLERANCE = 0.05;
static constexpr double HEIGHT_OF_EYE = 2.5; // m

// One body for each sixth of the horizon at most, at an altitude that crosses well
static constexpr uint32_t SECTORS = 6;
static constexpr double LOWEST_ALTITUDE = 20 * DEG_TO_RAD;
static constexpr double HIGHEST_ALTITUDE = 70 * DEG_TO_RAD;
static constexpr double BEST_ALTITUDE = 45 * DEG_TO_RAD;

// The first sight of every scenario; the others follow at the scenario's interval, within the hour
static constexpr reference_time_t FIRST_SIGHT = { 2026, 9, 13, 21, 0, 0 };

typedef struct scenario_t {
    const char *name;
    double latitude;        // Of the fix: the observer at the last sight
    double longitude;
    double course;          // Degrees, true
    double speed;           // Knots; 0 is stationary
    uint32_t minutesApart;
    int expected;           // fix_result_t outcome
} scenario_t;

static const char *outcome_name(const int outcome) {
    return outcome == fix_result_t::CONVERGED ? "converged" :
           outcome == fix_result_t::DIVERGED ? "diverged" :
           outcome == fix_result_t::RUN_TOO_LONG ? "run too long" : "no fix";
}

static timepoint_t sight_time(const uint32_t minutesLater) {
    reference_time_t time = FIRST_SIGHT;
    const uint32_t minutes = time.hour * 60 + time.minute + minutesLater;
    time.hour = minutes / 60;
    time.minute = minutes % 60;

    return test_timepoint(time);
}

static bool horizon_position(const uint8_t body, const timepoint_t &time, const Vector3D &location,
                             horizon_position_t *position) {
    return test_compute_almanac(time, body, &testAlmanac) &&
           compute_horizon_position(&testAlmanac, location, HEIGHT_OF_EYE, position);
}

/*
 * The bodies for the sights: in each sixth of the horizon the one nearest 45 degrees up, between 20 and 70, from the
 * stars and the planets and the moon. Returns how many were found
 */
static uint32_t choose_bodies(const timepoint_t &time, const Vector3D &location, uint8_t *bodies) {
    uint8_t best[SECTORS];
    double bestScore[SECTORS];

    for (uint32_t s = 0; s < SECTORS; s++) {
        best[s] = STAR_INVALID;
        bestScore[s] = INFINITY;
    }

    const uint8_t SOLAR_CANDIDATES[] = { SOLAR_MOON, SOLAR_VENUS, SOLAR_MARS, SOLAR_JUPITER, SOLAR_SATURN };
    const size_t candidates = REFERENCE_STAR_COUNT + sizeof(SOLAR_CANDIDATES);

    for (size_t c = 0; c < candidates; c++) {
        const uint8_t body = c < REFERENCE_STAR_COUNT ? STAR(c) : SOLAR_CANDIDATES[c - REFERENCE_STAR_COUNT];
        horizon_position_t position;
        const bool placed = horizon_position(body, time, location, &position);

        if (!placed || position.geometricAltitude < LOWEST_ALTITUDE || position.geometricAltitude > HIGHEST_ALTITUDE) {
            continue;
        }

        const uint32_t sector = (uint32_t) (position.azimuth / (2 * M_PI / SECTORS)) % SECTORS;
        const double score = fabs(position.geometricAltitude - BEST_ALTITUDE);

        if (score < bestScore[sector]) {
            bestScore[sector] = score;
            best[sector] = body;
        }
    }

    uint32_t count = 0;

    for (uint32_t s = 0; s < SECTORS; s++) {
        if (best[s] != STAR_INVALID) {
            bodies[count++] = best[s];
        }
    }

    return count;
}

// Both copies, the card's and the flash's: a flash copy left behind would be read as the file
static bool remove_working_file(const working_path_t &path) {
    return unlink_own_file(working_path(path));
}

// Every working file of the self test's set gone, so that each scenario starts empty
static bool clear_working_files() {
    return observationList.clear() && interceptList.clear() && fixList.clear() &&
           remove_working_file(ASTRO_RESULTS) && remove_working_file(ASTRO_RESULT_OBSERVATIONS) &&
           remove_working_file(ASTRO_RESULT_INTERCEPTS);
}

// The sight of a body as read from the observer's place at the time, reduced and stored as the wizard does
static bool add_sight(const uint8_t body, const timepoint_t &time, const Vector3D &observer) {
    horizon_position_t position;
    const bool placed = horizon_position(body, time, observer, &position);

    if (!placed || !position.observable) {
        LOG_ERROR("ER1003", "Self test: no sight of body %u could be made", (unsigned) body);
        return false;
    }

    testObservation = observation_t();
    step0_set_measurements(&testObservation, body, time, position.sextantAltitude, LIMB_CENTER, 0, HEIGHT_OF_EYE);

    for (int i = 0; i < reduce_sight.length && testObservation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&testObservation);
    }

    if (testObservation.state != observation_t::COMPLETE) {
        LOG_ERROR("ER1004", "Self test: the sight of body %u could not be reduced", (unsigned) body);
        return false;
    }

    const bool added = observationList.addObservation(&testObservation);

    if (!added) {
        LOG_ERROR("ER1005", "Self test: the sight of body %u could not be stored", (unsigned) body);
    }

    return added;
}

// The latest result in the result log, as the plot reads it
static bool read_last_result(result_entry_t *entry) {
    const bool opened = resultLog.begin();

    if (!opened) {
        return false;
    }

    const uint32_t count = resultLog.results.getCount();
    const bool fetched = count > 0 && resultLog.results.get(count - 1, entry);
    resultLog.end();

    return fetched;
}

// Where the observer was at a sight: back from the fix along the rhumb line of the run
static bool observer_at(const scenario_t &scenario, const position_coords &fix, const double hoursBeforeFix,
                        position_coords *observer) {
    if (scenario.speed == 0) {
        *observer = fix;
        return true;
    }

    return loxodrome_destination(fix, normalise_course(scenario.course + 180), scenario.speed * hoursBeforeFix,
                                 observer);
}

static void run_scenario(self_test_t *test, const scenario_t &scenario) {
    char name[128];
    const position_coords fix = position_at_lat_lon(scenario.latitude, scenario.longitude);

    uint8_t bodies[SECTORS];
    const uint32_t count = choose_bodies(sight_time(0), fix.location, bodies);

    snprintf(name, sizeof(name), "%s: bodies spread round the horizon", scenario.name);

    if (!check_at_least(test, name, count, 3, "")) {
        return;
    }

    snprintf(name, sizeof(name), "%s: working files cleared", scenario.name);

    if (!check_true(test, name, clear_working_files())) {
        return;
    }

    const uint32_t lastMinute = (count - 1) * scenario.minutesApart;

    for (uint32_t k = 0; k < count; k++) {
        const uint32_t minute = k * scenario.minutesApart;
        position_coords observer;
        const bool placed = observer_at(scenario, fix, (lastMinute - minute) / 60.0, &observer);

        snprintf(name, sizeof(name), "%s: sight %lu of body %u made", scenario.name, (unsigned long) (k + 1),
                 (unsigned) bodies[k]);

        if (!check_true(test, name, placed && add_sight(bodies[k], sight_time(minute), observer.location))) {
            return;
        }
    }

    fix_result_t result;
    const bool calculated = calculate_fix(DEFAULT_SHAPE_RATIO_THRESHOLD, scenario.course, scenario.speed, &result);

    snprintf(name, sizeof(name), "%s: calculated", scenario.name);

    if (!check_true(test, name, calculated)) {
        return;
    }

    snprintf(name, sizeof(name), "%s: outcome %s, expected %s", scenario.name, outcome_name(result.outcome),
             outcome_name(scenario.expected));
    check_true(test, name, result.outcome == scenario.expected);

    const double run = scenario.speed * lastMinute / 60.0;
    snprintf(name, sizeof(name), "%s: run from the first sight to the last", scenario.name);
    check_near(test, name, result.runDistance, run, 1e-9, " nm");

    // The plot reads the result back from the log, and shows the run from there
    result_entry_t logged;
    const bool read = read_last_result(&logged);
    snprintf(name, sizeof(name), "%s: the result log keeps the run and the fix time", scenario.name);
    check_true(test, name, read && logged.fix.outcome == result.outcome && logged.fix.runCourse == result.runCourse &&
                           logged.fix.runSpeed == result.runSpeed && logged.fix.runDistance == result.runDistance &&
                           logged.fix.fixTime.hour == result.fixTime.hour &&
                           logged.fix.fixTime.minute == result.fixTime.minute);

    if (scenario.expected != fix_result_t::CONVERGED || result.outcome != fix_result_t::CONVERGED) {
        return;
    }

    const double miss = great_circle_nm(result.position.location, fix.location);
    snprintf(name, sizeof(name), "%s: fix from the true position, %lu sights", scenario.name, (unsigned long) count);
    check_at_most(test, name, miss, FIX_TOLERANCE, " nm");

    const timepoint_t last = sight_time(lastMinute);
    snprintf(name, sizeof(name), "%s: fix for the time of the last sight", scenario.name);
    check_true(test, name, result.fixTime.hour == last.hour && result.fixTime.minute == last.minute);

    if (scenario.speed == 0) {
        return;
    }

    // The same sights taken as stationary: the run must matter, or the test proves nothing
    fix_result_t stationary;
    const bool stationaryCalculated = calculate_fix(DEFAULT_SHAPE_RATIO_THRESHOLD, 0, 0, &stationary);
    const double stationaryMiss = stationaryCalculated && stationary.outcome == fix_result_t::CONVERGED
                                      ? great_circle_nm(stationary.position.location, fix.location)
                                      : INFINITY;

    snprintf(name, sizeof(name), "%s: the same sights taken as stationary miss by more", scenario.name);
    check_at_least(test, name, stationaryMiss, run / 4, " nm");
}

static void wrap_test_fixes(self_test_t *test) {
    const scenario_t SCENARIOS[] = {
        { "Stationary", 45.5, -30.25, 0, 0, 4, fix_result_t::CONVERGED },
        { "Running 063 at 12 kn", 45.5, -30.25, 63, 12, 4, fix_result_t::CONVERGED },
        { "Running 280 at 25 kn, 68N", 68.0, 15.0, 280, 25, 8, fix_result_t::CONVERGED },
        { "Running 120 at 60 kn", 45.5, -30.25, 120, 60, 12, fix_result_t::RUN_TOO_LONG },
    };

    for (const scenario_t &scenario : SCENARIOS) {
        test_note(test, "%s, fix at %.4f, %.4f, sights %lu minutes apart", scenario.name, scenario.latitude,
                  scenario.longitude, (unsigned long) scenario.minutesApart);
        run_scenario(test, scenario);
    }
}

void test_fixes(self_test_t *test) {
    const bool switched = use_self_test_files(true);

    if (!check_true(test, "the self test's working files in use", switched)) {
        return;
    }

    test_note(test, "working files in %s; the navigator's are not touched", SELF_TEST_FOLDER);
    wrap_test_fixes(test);

    use_self_test_files(false);
}
