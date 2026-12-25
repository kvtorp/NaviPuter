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
#include <angles.h>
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

// Every working file of the self test's set gone, the result log at every place, so that each scenario starts empty
static bool clear_working_files() {
    return observationList.clear() && interceptList.clear() && fixList.clear() && remove_result_logs();
}

// The sight of a body as read from the observer's place at the time, reduced and stored as the wizard does
static bool add_sight(const uint8_t body, const timepoint_t &time, const Vector3D &observer) {
    horizon_position_t position;
    const bool placed = horizon_position(body, time, observer, &position);

    if (!placed || !position.observable) {
        LOG_ERROR("ER1003", "Self test: no sight of body %u could be made", (unsigned) body);
        return false;
    }

    const std::unique_ptr<observation_t> held = test_observation();

    if (!held) {
        return false;
    }

    observation_t &observation = *held;
    step0_set_measurements(&observation, body, time, position.sextantAltitude, LIMB_CENTER, 0, HEIGHT_OF_EYE);

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    if (observation.state != observation_t::COMPLETE) {
        LOG_ERROR("ER1004", "Self test: the sight of body %u could not be reduced", (unsigned) body);
        return false;
    }

    const bool added = observationList.addObservation(&observation);

    if (!added) {
        LOG_ERROR("ER1005", "Self test: the sight of body %u could not be stored", (unsigned) body);
    }

    return added;
}

// The latest result in the result log, as the plot reads it
static bool read_last_result(result_entry_t *entry) {
    ResultLog &resultLog = resultLogs[result_log_history()];
    const bool opened = resultLog.begin();

    if (!opened) {
        return false;
    }

    const uint32_t count = resultLog.results.getCount();
    const bool fetched = count > 0 && resultLog.results.get(count - 1, entry);
    resultLog.end();

    return fetched;
}

/*
 * The result log's reduction of each sight, as the navigator checks it by hand from the Plot: Hc from its GHA and
 * declination at the fix, with the geodetic latitude, which with the residual must meet its Ho. Stationary only: with a
 * run the circle's centre is the ground position moved on, not the GHA's
 */
static void check_hand_reduction(self_test_t *test, const char *scenario, const result_entry_t &logged) {
    char name[128];
    ResultLog &resultLog = resultLogs[result_log_history()];
    const bool opened = resultLog.begin();
    const double latitude = deg2rad(logged.fix.position.latitude);
    const double longitude = deg2rad(logged.fix.position.longitude);
    double worst = 0;
    uint32_t checked = 0;

    for (uint32_t i = 0; opened && i < logged.observationCount; i++) {
        result_observation_t sight;

        if (!resultLog.observations.get(logged.firstObservation + i, &sight)) {
            continue;
        }

        const double hourAngle = sight.greenwichHourAngle + longitude;
        const double computed = asin(sin(latitude) * sin(sight.declination) +
                                     cos(latitude) * cos(sight.declination) * cos(hourAngle));
        const double off = fabs(rad2deg(sight.observedAltitude - computed) * 60 - sight.residual);
        worst = off > worst ? off : worst;
        checked++;
    }

    if (opened) {
        resultLog.end();
    }

    snprintf(name, sizeof(name), "%s: every sight of the result log read back", scenario);
    check_true(test, name, opened && checked == logged.observationCount && checked > 0);
    snprintf(name, sizeof(name), "%s: Hc by hand from GHA and Dec, plus the residual, meets Ho", scenario);
    check_at_most(test, name, worst, 0.1, "'");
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
        check_hand_reduction(test, scenario.name, logged);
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

/*
 * Sights as entered by hand, from tools/test_sights/2030-02-20_mauritius.txt: altitudes read in Stellarium to 0.01
 * degree, the centre of each body with refraction, height of eye 0, so up to 0.3' off each. One sight is botched on
 * purpose, its decimals swapped, as a navigator might write it down; the fix is calculated with it, and again after
 * the navigator excludes it, as the observation screens do
 */
typedef struct entered_sight_t {
    uint8_t minute;         // After 22:00 UTC on 2030-02-20
    const char *body;       // A star's name in the catalogue, or Moon or Jupiter
    double altitude;        // Degrees, as read
} entered_sight_t;

typedef struct entered_set_t {
    const char *name;
    double latitude;        // Of the fix: the observer at the last sight
    double longitude;
    double course;          // Degrees, true
    double speed;           // Knots; 0 is stationary
    const entered_sight_t *sights;
    uint32_t count;
    uint32_t botched;       // The number of the botched sight, from 0
} entered_set_t;

// nm. Each sight off by up to 0.3', and the botched one, if not caught, pulls further
static constexpr double ENTERED_TOLERANCE = 0.5;

static const entered_sight_t STATIONARY_SIGHTS[] = {
    { 0, "Moon", 76.39 }, { 2, "Jupiter", 36.96 }, { 4, "Rigil Kentaurus", 38.94 }, { 6, "Canopus", 19.11 },
    { 8, "Sirius", 16.20 }, { 10, "Procyon", 21.54 }, { 12, "Arcturus", 39.84 }, { 14, "Moon", 77.71 },
    { 16, "Jupiter", 39.97 },
};

static const entered_sight_t RUNNING_SIGHTS[] = {
    { 0, "Moon", 76.39 }, { 2, "Jupiter", 36.07 }, { 4, "Rigil Kentaurus", 38.93 }, { 6, "Canopus", 19.06 },
    { 8, "Sirius", 16.15 }, { 10, "Procyon", 21.49 }, { 12, "Arcturus", 39.94 }, { 14, "Moon", 77.82 },
    { 16, "Jupiter", 40.05 },
};

// The body of a name: the moon, Jupiter, or a star of the catalogue; STAR_INVALID if none
static uint8_t body_named(const char *name) {
    if (strcmp(name, "Moon") == 0) {
        return SOLAR_MOON;
    }

    if (strcmp(name, "Jupiter") == 0) {
        return SOLAR_JUPITER;
    }

    for (size_t n = 0; n < REFERENCE_STAR_COUNT; n++) {
        if (strcmp(REFERENCE_STAR_NAMES[n], name) == 0) {
            return STAR(n);
        }
    }

    return STAR_INVALID;
}

// A sight as the observation wizard takes it: body, time, altitude, the centre, no index error
static bool add_entered_sight(const entered_sight_t &sight) {
    const uint8_t body = body_named(sight.body);
    const reference_time_t time = { 2030, 2, 20, 22, sight.minute, 0 };

    if (body == STAR_INVALID) {
        LOG_ERROR("ER1023", "Self test: no body named %s", sight.body);
        return false;
    }

    const std::unique_ptr<observation_t> held = test_observation();

    if (!held) {
        return false;
    }

    observation_t &observation = *held;
    step0_set_measurements(&observation, body, test_timepoint(time), sight.altitude * DEG_TO_RAD, LIMB_CENTER, 0,
                           0);

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    if (observation.state != observation_t::COMPLETE) {
        LOG_ERROR("ER1024", "Self test: the sight of %s could not be reduced", sight.body);
        return false;
    }

    return observationList.addObservation(&observation);
}

// The botched sight left out, as the navigator does from the observation screens
static bool exclude_sight(const uint32_t number) {
    const std::unique_ptr<observation_t> held = test_observation();

    if (!held) {
        return false;
    }

    observation_t &observation = *held;
    const bool read = observationList.getObservation(number, &observation);
    observation.state = observation_t::EXCLUDED;

    if (!read || !observationList.setObservation(number, &observation)) {
        LOG_ERROR("ER1025", "Self test: observation %lu could not be excluded", (unsigned long) number);
        return false;
    }

    return true;
}

static void check_entered_fix(self_test_t *test, const entered_set_t &set, const char *when,
                              const position_coords &truth, const bool calculated, const fix_result_t &result) {
    char name[128];

    snprintf(name, sizeof(name), "%s, %s: converged", set.name, when);
    const bool converged = check_true(test, name, calculated && result.outcome == fix_result_t::CONVERGED);
    test_note(test, "%s, %s: %lu sights, %lu used, %lu suspect, %lu inaccurate, CEP50 %.2f nm", set.name, when,
              (unsigned long) result.sightCount, (unsigned long) result.usedCount,
              (unsigned long) result.suspectCount, (unsigned long) result.inaccurateCount, result.cep50);

    if (!converged) {
        return;
    }

    snprintf(name, sizeof(name), "%s, %s: fix from the true position", set.name, when);
    check_at_most(test, name, great_circle_nm(result.position.location, truth.location), ENTERED_TOLERANCE, " nm");
}

static void run_entered_set(self_test_t *test, const entered_set_t &set) {
    char name[128];
    const position_coords truth = position_at_lat_lon(set.latitude, set.longitude);

    snprintf(name, sizeof(name), "%s: working files cleared", set.name);

    if (!check_true(test, name, clear_working_files())) {
        return;
    }

    bool added = true;

    for (uint32_t k = 0; k < set.count && added; k++) {
        added = add_entered_sight(set.sights[k]);
    }

    snprintf(name, sizeof(name), "%s: %lu sights entered", set.name, (unsigned long) set.count);

    if (!check_true(test, name, added)) {
        return;
    }

    fix_result_t result;
    const bool calculated = calculate_fix(DEFAULT_SHAPE_RATIO_THRESHOLD, set.course, set.speed, &result);
    check_entered_fix(test, set, "with the botched sight", truth, calculated, result);

    const std::unique_ptr<observation_t> held = test_observation();

    if (!check_true(test, "memory for an observation", held != nullptr)) {
        return;
    }

    observation_t &observation = *held;

    // Caught: the botched sight, and only it, in no averaged intercept
    const bool botchedRead = observationList.getObservation(set.botched, &observation);
    snprintf(name, sizeof(name), "%s: the botched sight, and no other, found suspect", set.name);
    check_true(test, name, botchedRead && observation.state == observation_t::SUSPECT &&
                           result.suspectCount == 1 && result.inaccurateCount == 0);

    snprintf(name, sizeof(name), "%s: the botched sight excluded", set.name);

    if (!check_true(test, name, exclude_sight(set.botched))) {
        return;
    }

    fix_result_t again;
    const bool calculatedAgain = calculate_fix(DEFAULT_SHAPE_RATIO_THRESHOLD, set.course, set.speed, &again);
    check_entered_fix(test, set, "without it", truth, calculatedAgain, again);

    snprintf(name, sizeof(name), "%s: without it, one sight fewer, none suspect or inaccurate", set.name);
    check_true(test, name, calculatedAgain && again.sightCount + 1 == set.count && again.suspectCount == 0 &&
                           again.inaccurateCount == 0);
}

static void test_entered_fixes(self_test_t *test) {
    const entered_set_t SETS[] = {
        { "Entered, stationary", -19.0, 57.0, 0, 0, STATIONARY_SIGHTS,
          sizeof(STATIONARY_SIGHTS) / sizeof(STATIONARY_SIGHTS[0]), 1 },
        { "Entered, running 045 at 30 kn", -18.905, 57.1, 45, 30, RUNNING_SIGHTS,
          sizeof(RUNNING_SIGHTS) / sizeof(RUNNING_SIGHTS[0]), 1 },
    };

    for (const entered_set_t &set : SETS) {
        test_note(test, "%s, fix at %.4f, %.4f", set.name, set.latitude, set.longitude);
        run_entered_set(test, set);
    }
}

/*
 * Sights taken by a wrong watch or calendar: each altitude as read at the true time, entered with the watch's. The
 * stars agree all the same, and the Moon alone gives it away (MOON_OFF). The full Moon in the east of evening twilight
 */
typedef struct watch_scenario_t {
    const char *name;
    uint8_t day;            // Of December 2026, as entered; the sights are taken on the 23rd
    uint8_t hour;           // As entered; the sights are taken in the 18th
    uint8_t minutes;        // The watch fast by so many more
    bool twoMoons;          // The Moon first and last, or first only
    double moonError;       // Degrees, of the second Moon sight
    bool off;               // The Moon expected found off
} watch_scenario_t;

static bool add_watch_sight(const char *name, const uint8_t minute, const watch_scenario_t &scenario,
                            const double error) {
    const uint8_t body = body_named(name);
    const reference_time_t taken = { 2026, 12, 23, 18, minute, 0 };
    const reference_time_t entered = { 2026, 12, scenario.day, scenario.hour, (uint8_t) (minute + scenario.minutes), 0 };
    const position_coords observer = position_at_lat_lon(50, -20);
    horizon_position_t position;

    if (body == STAR_INVALID || !horizon_position(body, test_timepoint(taken), observer.location, &position)) {
        LOG_ERROR("ER1026", "Self test: no sight of %s could be made", name);
        return false;
    }

    const std::unique_ptr<observation_t> held = test_observation();

    if (!held) {
        return false;
    }

    observation_t &observation = *held;
    step0_set_measurements(&observation, body, test_timepoint(entered), position.sextantAltitude + error * DEG_TO_RAD,
                           LIMB_CENTER, 0, HEIGHT_OF_EYE);

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    return observation.state == observation_t::COMPLETE && observationList.addObservation(&observation);
}

static void test_watch(self_test_t *test) {
    const watch_scenario_t SCENARIOS[] = {
        { "Watch right", 23, 18, 0, true, 0, false },
        { "Watch right, one Moon sight of two bad", 23, 18, 0, true, 1, false },
        { "Watch an hour fast", 23, 19, 0, true, 0, true },
        { "Watch an hour slow", 23, 17, 0, true, 0, true },
        { "Calendar a day fast", 24, 18, 0, true, 0, true },
        // 4.4 nm off: too little for one Moon sight, enough for two that agree
        { "Watch 10 minutes fast, one Moon sight", 23, 18, 10, false, 0, false },
        { "Watch 10 minutes fast, two Moon sights", 23, 18, 10, true, 0, true },
    };
    const char *const STARS[] = { "Polaris", "Capella", "Hamal", "Diphda", "Altair", "Kochab" };

    for (const watch_scenario_t &scenario : SCENARIOS) {
        char name[128];
        bool added = clear_working_files() && add_watch_sight("Moon", 10, scenario, 0);
        uint8_t minute = 12;

        for (const char *star : STARS) {
            added = added && add_watch_sight(star, minute, scenario, 0);
            minute += 2;
        }

        added = added && (!scenario.twoMoons || add_watch_sight("Moon", 30, scenario, scenario.moonError));
        snprintf(name, sizeof(name), "%s: sights entered", scenario.name);

        if (!check_true(test, name, added)) {
            return;
        }

        fix_result_t result;
        const bool calculated = calculate_fix(DEFAULT_SHAPE_RATIO_THRESHOLD, 0, 0, &result);
        snprintf(name, sizeof(name), "%s: the Moon %s", scenario.name, scenario.off ? "found off" : "not found off");
        check_true(test, name, calculated && result.outcome == fix_result_t::CONVERGED &&
                               (result.shape == fix_result_t::MOON_OFF) == scenario.off);
    }
}

/*
 * The emergency fix from two sights (fix-scoring.md, scenario 4): with the body on the left given, the true point is
 * found; given the other way round, its mirror, far off. Two bodies a third of the horizon apart, so they cut well;
 * facing between them, the left one is the one whose azimuth the right one's follows clockwise, by under 180
 */
static void test_two_sight_fix(self_test_t *test) {
    const position_coords truth = position_at_lat_lon(45.5, -30.25);
    const timepoint_t time = sight_time(0);
    uint8_t bodies[SECTORS];
    const uint32_t count = choose_bodies(time, truth.location, bodies);

    if (!check_at_least(test, "Two-sight fix: bodies to choose from", count, 3, "")) {
        return;
    }

    horizon_position_t first;
    horizon_position_t second;
    const bool placed = horizon_position(bodies[0], time, truth.location, &first) &&
                        horizon_position(bodies[2], time, truth.location, &second);
    const bool made = placed && clear_working_files() && add_sight(bodies[0], time, truth.location) &&
                      add_sight(bodies[2], sight_time(1), truth.location);

    if (!check_true(test, "Two-sight fix: two sights made", made)) {
        return;
    }

    const double clockwise = fmod(second.azimuth - first.azimuth + 4 * M_PI, 2 * M_PI);
    const uint32_t left = clockwise < M_PI ? 0 : 1;
    test_note(test, "Two-sight fix: bodies %u at %.0f and %u at %.0f degrees, observation %lu on the left",
              (unsigned) bodies[0], first.azimuth * RAD_TO_DEG, (unsigned) bodies[2], second.azimuth * RAD_TO_DEG,
              (unsigned long) (left + 1));

    fix_result_t result;
    const bool calculated = calculate_two_sight_fix(left, 1 - left, DEFAULT_SHAPE_RATIO_THRESHOLD, 0, 0, &result);
    const double miss = calculated && result.outcome == fix_result_t::CONVERGED
                            ? great_circle_nm(result.position.location, truth.location) : INFINITY;
    check_at_most(test, "Two-sight fix: left and right as seen, the true point", miss, FIX_TOLERANCE, " nm");
    check_true(test, "Two-sight fix: one intercept, the observer's", calculated && result.interceptCount == 1);

    fix_result_t mirror;
    const bool swapped = calculate_two_sight_fix(1 - left, left, DEFAULT_SHAPE_RATIO_THRESHOLD, 0, 0, &mirror);
    const double mirrorMiss = swapped && mirror.outcome == fix_result_t::CONVERGED
                                  ? great_circle_nm(mirror.position.location, truth.location) : 0;
    check_at_least(test, "Two-sight fix: left and right swapped, the mirror point, far off", mirrorMiss, 300, " nm");

    // The other sights are not in a two-sight fix: a third one, far off, changes nothing
    const bool third = add_sight(bodies[1], sight_time(2), position_at_lat_lon(10, 10).location);
    fix_result_t withThird;
    const bool again = third &&
                       calculate_two_sight_fix(left, 1 - left, DEFAULT_SHAPE_RATIO_THRESHOLD, 0, 0, &withThird);
    const double thirdMiss = again && withThird.outcome == fix_result_t::CONVERGED
                                 ? great_circle_nm(withThird.position.location, truth.location) : INFINITY;
    check_at_most(test, "Two-sight fix: a third sight, far off, left out", thirdMiss, FIX_TOLERANCE, " nm");
}

// No fix, and why: one sight; the same star twice, a minute apart, too close together to cut
static void test_no_fix(self_test_t *test) {
    const watch_scenario_t right = { "No fix", 23, 18, 0, false, 0, false };
    fix_result_t result;

    const bool one = clear_working_files() && add_watch_sight("Capella", 12, right, 0) &&
                     calculate_fix(DEFAULT_SHAPE_RATIO_THRESHOLD, 0, 0, &result);
    check_true(test, "No fix: one sight, no fix", one && result.outcome == fix_result_t::NO_FIX &&
                                                       result.sightCount == 1);

    const bool two = clear_working_files() && add_watch_sight("Capella", 12, right, 0) &&
                     add_watch_sight("Capella", 13, right, 0) &&
                     calculate_fix(DEFAULT_SHAPE_RATIO_THRESHOLD, 0, 0, &result);
    check_true(test, "No fix: the same star a minute apart, the pair counted as too close",
               two && result.outcome == fix_result_t::NO_FIX && result.pairsTooClose == 1 &&
               result.pairsTouching == 0 && result.pairsCuttingBadly == 0);
}

void test_fixes(self_test_t *test) {
    const bool switched = use_self_test_files(true);

    if (!check_true(test, "the self test's working files in use", switched)) {
        return;
    }

    test_note(test, "working files in %s; the navigator's are not touched", SELF_TEST_FOLDER);
    wrap_test_fixes(test);
    test_entered_fixes(test);
    test_watch(test);
    test_no_fix(test);
    test_two_sight_fix(test);

    use_self_test_files(false);
}
