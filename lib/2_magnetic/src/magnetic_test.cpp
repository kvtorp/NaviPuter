#include "magnetic_test.h"
#include "magnetic_model.h"
#include "headings.h"
#include "compass_log.h"
#include "deviation.h"
#include <stars_test.h>
#include <geodesy.h>
#include <angles.h>
#include <persistence.h>
#include <device_clock.h>
#include <string.h>
#include <self_test.h>
#include <records.h>
#include <logging.h>
#include <fcntl.h>
#include <unistd.h>
#include <math.h>

/*
 * The magnetic model: the field the device makes from the navigator's magnetic.bin, against NOAA's 100 test values,
 * made by NOAA's own software; the decimal year; the zones near the magnetic poles; and in the self test's copies, a
 * newer model in one copy taking the place of the older in the others, the flash's and its header copy included.
 */

// The declination as printed, to 0.01 degrees
static constexpr double PRINTED_DECLINATION = 0.0051;

static void test_references(self_test_t *test) {
    double worstField = 0;
    double worstDeclination = 0;
    uint32_t failed = 0;

    for (size_t i = 0; i < MAGNETIC_REFERENCE_COUNT; i++) {
        const magnetic_reference_t &reference = MAGNETIC_REFERENCES[i];
        magnetic_field_t field;
        const bool found = magneticModel.field(reference.latitude, reference.longitude, reference.height,
                                               reference.year, &field);

        if (!found) {
            failed++;
            continue;
        }

        worstField = fmax(worstField, fmax(fabs(field.north - reference.north),
                                           fmax(fabs(field.east - reference.east), fabs(field.down - reference.down))));
        worstDeclination = fmax(worstDeclination, fabs(field.variation - reference.declination));
    }

    check_true(test, "NOAA's test values: the field found at every one", failed == 0);
    check_at_most(test, "NOAA's test values: the field X, Y, Z", worstField, MAGNETIC_TEST_FIELD, "nT");
    check_at_most(test, "NOAA's test values: the declination, against the printed", worstDeclination,
                  PRINTED_DECLINATION, "degrees");
}

static void test_year_and_zones(self_test_t *test) {
    timepoint_t time;
    time.year = 2025;
    time.month = 1;
    time.day = 1;
    check_near(test, "decimal year of 2025-01-01 00:00", decimal_year(time), 2025.0, 1e-12, "");

    // Day 183 of 365, at noon: 182.5 days gone
    time.month = 7;
    time.day = 2;
    time.hour = 12;
    check_near(test, "decimal year of 2025-07-02 12:00", decimal_year(time), 2025.5, 1e-12, "");

    // NOAA's test places: 89N 121W, H 1504 nT; 80N 96W, 2164 nT; 43N 93E, 24301 nT
    magnetic_field_t field;
    const bool blackout = magneticModel.field(89, -121, 28, 2025.0, &field) && field.zone == COMPASS_BLACKOUT;
    check_true(test, "89N 121W: the Blackout Zone", blackout);
    const bool caution = magneticModel.field(80, -96, 48, 2025.0, &field) && field.zone == COMPASS_CAUTION;
    check_true(test, "80N 96W: the Caution Zone", caution);
    const bool sound = magneticModel.field(43, 93, 65, 2025.0, &field) && field.zone == COMPASS_SOUND;
    check_true(test, "43N 93E: a compass to be trusted", sound);
    check_true(test, "2025.0 within the model's span", sound && !field.beyondSpan);

    const bool beyond = magneticModel.field(43, 93, 0, 2031.0, &field) && field.beyondSpan;
    check_true(test, "2031.0 beyond the model's span, still given", beyond);

    test_note(test, "a date long out of the model's span: the ER1908 line is expected");
    check_true(test, "the year 0, the time not set: no variation", !magneticModel.field(43, 93, 0, 0, &field));

    test_note(test, "the pole refused: the ER1901 line is expected");
    check_true(test, "the north pole: no variation", !magneticModel.field(90, 0, 0, 2025.0, &field));
}

// A file copied, up to length bytes
static bool copy_bytes(const char *from, const char *to, const size_t length) {
    uint8_t buffer[256];
    const int source = open(from, O_RDONLY);
    const int target = source >= 0 ? open(to, O_WRONLY | O_CREAT | O_TRUNC) : -1;
    size_t left = length;
    bool copied = source >= 0 && target >= 0;

    while (copied && left > 0) {
        const ssize_t got = read(source, buffer, left < sizeof(buffer) ? left : sizeof(buffer));
        copied = got >= 0 && (got == 0 || write(target, buffer, (size_t) got) == got);
        left = got > 0 ? left - (size_t) got : 0;
    }

    if (source >= 0) {
        close(source);
    }

    if (target >= 0) {
        close(target);
    }

    return copied;
}

// The navigator's model into every copy of the self test's, and its header into every header copy
static bool make_model_copies(const char *source) {
    char path[DATA_PATH_LENGTH];
    bool made = true;

    for (uint8_t copy = 0; made && copy < DATA_COPIES; copy++) {
        made = data_copy_path(copy, FILE_NAME_MAGNETIC_MODEL, path, sizeof(path)) &&
               copy_bytes(source, path, SIZE_MAX);

        for (uint8_t number = 0; made && number < data_header_copies(copy); number++) {
            made = data_header_copy_path(copy, number, FILE_NAME_MAGNETIC_MODEL, path, sizeof(path)) &&
                   copy_bytes(source, path, MagneticModelHeader::bufferLength);
        }
    }

    return made;
}

// The epoch of a copy, or 0 when it is not there or not sound
static double epoch_of(const char *path) {
    MagneticModelHeader header;
    const int descriptor = open(path, O_RDONLY);

    if (descriptor < 0) {
        return 0;
    }

    header.setFileDescriptor(descriptor);
    header.reset();
    header.read();
    close(descriptor);

    return header.getState() == RecordState::Synced ? header.getEpoch() : 0;
}

// The header of a copy given another epoch, saved: a newer model, as far as the copies can tell
static bool give_epoch(const char *path, const double epoch) {
    MagneticModelHeader header;
    const int descriptor = open(path, O_RDWR);

    if (descriptor < 0) {
        return false;
    }

    header.setFileDescriptor(descriptor);
    header.reset();
    header.read();
    const bool read = header.getState() == RecordState::Synced;

    if (read) {
        header.setEpoch(epoch);
        header.saveInto(descriptor, false);
    }

    close(descriptor);
    return read && header.getState() == RecordState::Synced;
}

static void wrap_test_supersede(self_test_t *test, const char *source) {
    char path[DATA_PATH_LENGTH];
    const uint8_t slot = data_file_slot(FILE_TYPE_MAGNETIC_MODEL, 0);
    const uint8_t newer = 1;
    const double newEpoch = 2026.0;

    const bool made = make_model_copies(source) && data_copy_path(newer, FILE_NAME_MAGNETIC_MODEL, path, sizeof(path)) &&
                      give_epoch(path, newEpoch);

    if (!check_true(test, "the model in the self test's copies, copy 2 given the epoch 2026.0", made)) {
        return;
    }

    // As the file check finds them: every copy sound
    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        copy_health_t &health = file_copy_health(slot, copy);
        health.lastCheckSound = true;
        health.damaged = false;
    }

    const uint8_t removed = magneticModel.supersede();
    check_true(test, "every copy of the older model removed", removed == DATA_COPIES - 1);

    bool repaired = true;

    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        const bool marked = file_copy_health(slot, copy).damaged;
        repaired = repaired && (!marked || magneticModel.repair(copy));
    }

    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        repaired = repaired && magneticModel.repairHeaderCopies(copy);
    }

    check_true(test, "the copies made again from the newer", repaired);

    bool allNewer = true;

    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        allNewer = allNewer && data_copy_path(copy, FILE_NAME_MAGNETIC_MODEL, path, sizeof(path)) &&
                   epoch_of(path) == newEpoch;

        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            allNewer = allNewer && data_header_copy_path(copy, number, FILE_NAME_MAGNETIC_MODEL, path, sizeof(path)) &&
                       epoch_of(path) == newEpoch;
        }
    }

    check_true(test, "every copy and header copy of the newer model", allNewer);

    magnetic_field_t field;
    const bool found = magneticModel.field(43, 93, 65, 2026.0, &field) && field.epoch == newEpoch;
    check_true(test, "the field made from the newer model", found);
}

static void test_supersede(self_test_t *test) {
    char source[DATA_PATH_LENGTH];
    bool found = false;

    // The navigator's file, found before switching to the self test's copies
    for (uint8_t copy = 0; !found && copy < DATA_COPIES; copy++) {
        found = data_copy_path(copy, FILE_NAME_MAGNETIC_MODEL, source, sizeof(source)) && file_exists(source);
    }

    if (!check_true(test, "the navigator's magnetic model found", found)) {
        return;
    }

    const bool switched = use_test_data_copies(true);

    if (check_true(test, "the self test's copies in use", switched)) {
        test_note(test, "a newer model in copy 2: the copies of the older are removed and made again");
        wrap_test_supersede(test, source);
    }

    use_test_data_copies(false);
}

/*
 * Headings at 43N 93E, the variation a fraction of a degree east (NOAA's test place): true as they are, magnetic less
 * the variation and marked M, typed magnetic made true again; true and marked T where no place is known. The setting
 * is put back as it was, and not saved
 */
static void test_headings(self_test_t *test) {
    const heading_reference_t before = Persistence.getHeadingReference();
    const timepoint_t then = get_now();
    timepoint_t now;
    now.year = 2025;
    now.month = 6;
    now.day = 1;
    now.hour = 12;
    set_now(now);

    position_p place;
    place.position.latitude = 43;
    place.position.longitude = 93;
    place.provenance = PROVIDED;
    position_p nowhere;
    char text[24];
    double variation = 0;
    double back = 0;

    const bool known = variation_at(place, &variation);
    check_true(test, "headings: a variation at 43N 93E, under 2 degrees east", known && variation > 0 && variation < 2);

    Persistence.setHeadingReference(HEADING_TRUE);
    format_heading(text, sizeof(text), 100, place);
    check_text(test, "headings true: 100 shown as it is", text, "100.0°");

    Persistence.setHeadingReference(HEADING_MAGNETIC);
    char expected[24];
    format_bearing(expected, sizeof(expected), 100 - variation);
    strncat(expected, "M", sizeof(expected) - strlen(expected) - 1);
    format_heading(text, sizeof(text), 100, place);
    check_text(test, "headings magnetic: 100 true less the variation, marked M", text, expected);

    format_heading(text, sizeof(text), 100, nowhere);
    check_text(test, "headings magnetic, no place: true, marked T", text, "100.0°T");

    back = heading_typed(heading_shown(100, place), place);
    check_true(test, "headings magnetic: typed magnetic, made true again", fabs(back - 100) < 1e-9);

    back = heading_typed(100, nowhere);
    check_true(test, "headings magnetic, no place: typed true, as marked", back == 100 && heading_letter(nowhere) == 'T');

    Persistence.setHeadingReference(before);
    set_now(then);
}

// ************** The deviation curve and the compass log

// A curve of every term, A to E, degrees: the deviation of a boat with an engine aft and a steel tank to starboard
static deviation_curve_t shaped_curve() {
    deviation_curve_t curve;
    const double coefficients[DEVIATION_MOST_TERMS] = { 1.0, 3.0, -2.0, 0.5, -0.3 };
    curve.terms = 5;
    memcpy(curve.coefficients, coefficients, sizeof(coefficients));
    return curve;
}

static const deviation_curve_t SHAPED = shaped_curve();

static void test_curve(self_test_t *test) {
    deviation_curve_t curve;
    DeviationFit fit;
    const double headings[] = { 0, 45, 90, 135, 180, 225, 270, 315 };

    for (const double heading : headings) {
        fit.add(heading, curve_deviation(SHAPED, heading));
    }

    const bool solved = fit.solve(&curve);

    for (const double heading : headings) {
        fit.residual(curve, heading, curve_deviation(SHAPED, heading));
    }

    fit.finish(&curve);
    double worst = 0;

    for (int i = 0; i < DEVIATION_MOST_TERMS; i++) {
        worst = fmax(worst, fabs(curve.coefficients[i] - SHAPED.coefficients[i]));
    }

    check_true(test, "deviation curve: 8 headings, 5 terms, checked", solved && curve.terms == 5 && curve.checked);
    check_at_most(test, "deviation curve: A to E found again", worst, 1e-9, "degrees");
    check_at_most(test, "deviation curve: no residual", curve.largest, 1e-9, "degrees");

    // Three headings: A B C alone; with one off by a degree, nothing to check the curve by
    DeviationFit three;
    three.add(10, 2.0);
    three.add(130, -1.0);
    three.add(250, 0.5);
    const bool threeSolved = three.solve(&curve);
    check_true(test, "deviation curve: 3 observations, 3 terms, unchecked", threeSolved && curve.terms == 3);
    check_near(test, "deviation curve: through the three", curve_deviation(curve, 130), -1.0, 1e-9, "degrees");

    // North and south alone: sin is 0 at both, B cannot be told, so A alone
    DeviationFit northSouth;
    northSouth.add(0, 1.0);
    northSouth.add(180, 2.0);
    northSouth.add(0, 1.2);
    const bool northSouthSolved = northSouth.solve(&curve);
    check_true(test, "deviation curve: north and south alone, A alone", northSouthSolved && curve.terms == 1);
    check_near(test, "deviation curve: A the mean", curve.coefficients[0], 4.2 / 3, 1e-9, "degrees");

    // Compass from magnetic, and back: the iteration converges
    double worstBack = 0;

    for (int magnetic = 0; magnetic < 360; magnetic += 15) {
        const double compass = compass_from_magnetic(SHAPED, magnetic);
        const double again = compass + curve_deviation(SHAPED, compass);
        worstBack = fmax(worstBack, fabs(remainder(again - magnetic, 360)));
    }

    check_at_most(test, "compass from magnetic, and back, every 15 degrees", worstBack, 1e-9, "degrees");
}

static compass_observation_t card_entry(const double compass, const double deviation) {
    compass_observation_t observation;
    observation.kind = COMPASS_CARD;
    observation.compass = compass;
    observation.reference = compass + deviation;
    return observation;
}

static void wrap_test_compass_log(self_test_t *test) {
    const double headings[] = { 0, 45, 90, 135, 180, 225, 270, 315 };
    bool added = compassLog.begin();

    for (const double heading : headings) {
        compass_observation_t observation = card_entry(heading, curve_deviation(SHAPED, heading));
        added = added && compassLog.add(&observation);
    }

    // One far off, as a misread card: left out, and the curve as before
    compass_observation_t wrong = card_entry(100, 20);
    added = added && compassLog.add(&wrong);
    check_true(test, "compass log: 9 card entries added", added && compassLog.count() == 9);

    deviation_curve_t curve;
    const bool skewed = deviation_curve(&curve) && curve.largest > 5;
    check_true(test, "compass log: the misread entry shows in the residuals", skewed);

    const bool leftOut = compassLog.begin() && compassLog.setUsed(8, false);
    const bool clean = leftOut && deviation_curve(&curve) && curve.observations == 8 && curve.largest < 1e-9;
    check_true(test, "compass log: the misread entry left out, the curve as made", clean);

    // Taken out from the middle: the ones after it moved down, each at its new place
    compass_observation_t observation;
    const bool removed = compassLog.begin() && compassLog.remove(2) && compassLog.count() == 8;
    const bool moved = removed && compassLog.get(2, &observation) && observation.slot == 2 && observation.compass == 135;
    check_true(test, "compass log: the third taken out, the fourth in its place", moved);

    // Another device's log, holding one of these changed and one new: merged in, nothing taken out
    char otherPath[DATA_PATH_LENGTH];
    snprintf(otherPath, sizeof(otherPath), "%s.other", compassLog.path());
    unlink(otherPath);
    const working_path_t otherPaths = { otherPath, otherPath };
    CompassLog other = CompassLog(otherPaths, false);

    compass_observation_t first;
    const bool read = compassLog.get(0, &first);
    compass_observation_t changed = first;
    changed.used = false;
    changed.version = first.version + 1;
    compass_observation_t fresh = card_entry(200, 1.5);
    fresh.creator.device = 0x123456789A;
    fresh.creator.boot = 7;
    fresh.version = 1;
    bool one = false;
    bool updatedOne = false;
    const bool written = read && other.begin() && other.take(changed, &one, &updatedOne) &&
                         other.take(fresh, &one, &updatedOne);

    uint32_t mergedAdded = 0;
    uint32_t mergedUpdated = 0;
    const bool merged = written && merge_compass_logs(other, compassLog, &mergedAdded, &mergedUpdated);
    other.end();
    unlink(otherPath);

    compass_observation_t after;
    const bool afterRead = merged && compassLog.get(0, &after);
    check_true(test, "compass log: merged, 1 added, 1 updated, 9 now",
               merged && mergedAdded == 1 && mergedUpdated == 1 && compassLog.count() == 9);
    check_true(test, "compass log: the updated one as the other device left it", afterRead && !after.used);

    const bool cleared = compassLog.clear() && compassLog.count() == 0;
    check_true(test, "compass log: cleared", cleared);
    compassLog.end();
    check_true(test, "compass log: no curve without observations", !deviation_curve(&curve));
}

/*
 * Compass headings at 43N 93E, the self test's compass log holding the shaped curve: true less the variation, then the
 * deviation found by iteration, marked C, and typed back to true; without the log, magnetic
 */
static void wrap_test_compass_headings(self_test_t *test) {
    position_p place;
    place.position.latitude = 43;
    place.position.longitude = 93;
    place.provenance = PROVIDED;
    double variation = 0;
    char text[24];

    Persistence.setHeadingReference(HEADING_COMPASS);
    check_true(test, "compass headings, no curve: magnetic", heading_letter(place) == 'M');

    bool added = compassLog.begin();

    for (int heading = 0; heading < 360; heading += 45) {
        compass_observation_t observation = card_entry(heading, curve_deviation(SHAPED, heading));
        added = added && compassLog.add(&observation);
    }

    compassLog.end();
    const bool varied = added && variation_at(place, &variation);
    const double compass = compass_from_magnetic(SHAPED, 100 - variation);
    char expected[24];
    format_heading_in(expected, sizeof(expected), compass, 'C');
    format_heading(text, sizeof(text), 100, place);

    check_true(test, "compass headings: a curve, marked C", varied && heading_letter(place) == 'C');
    check_text(test, "compass headings: 100 true as the compass reads it", text, expected);
    check_near(test, "compass headings: typed compass, made true again", heading_typed(compass, place), 100, 1e-9,
               "degrees");

    compassLog.begin();
    compassLog.clear();
    compassLog.end();
}

/*
 * A body steered towards: at each of the Skyfield references with the body between 0 and 40 degrees up, the compass
 * read as the true azimuth less the variation less 2 degrees, so that the observation must give a deviation of 2 east.
 * The azimuth is Skyfield's, made apart from the device (tools/make_test_references.py)
 */
static void test_body_observations(self_test_t *test) {
    uint32_t tried = 0;
    uint32_t made = 0;
    double worst = 0;

    for (size_t i = 0; i < HORIZON_REFERENCE_COUNT; i++) {
        const horizon_reference_t &reference = HORIZON_REFERENCES[i];

        if (reference.altitude < 0 || reference.altitude > 40) {
            continue;
        }

        timepoint_t time;
        time.year = reference.time.year;
        time.month = reference.time.month;
        time.day = reference.time.day;
        time.hour = reference.time.hour;
        time.minute = reference.time.minute;
        time.second = reference.time.second;
        const position_coords place = position_at_lat_lon(reference.latitude, reference.longitude);

        magnetic_field_t field;
        compass_observation_t observation;
        tried++;

        const bool varied = magneticModel.field(place, time, &field);
        const double compass = reference.azimuth - field.variation - 2;
        const bool observed = varied && body_observation(reference.body, time, place, 0, compass, &observation);

        if (!observed) {
            continue;
        }

        made++;
        worst = fmax(worst, fabs(remainder(observation_deviation(observation) - 2, 360)));
    }

    check_true(test, "bodies steered towards: an observation at every reference up 0 to 40 degrees",
               tried > 0 && made == tried);
    check_at_most(test, "bodies steered towards: the deviation, by Skyfield's azimuths", worst, 0.01, "degrees");
    test_note(test, "%lu references between 0 and 40 degrees up", (unsigned long) tried);
}

static void test_compass(self_test_t *test) {
    const heading_reference_t before = Persistence.getHeadingReference();
    const timepoint_t then = get_now();
    timepoint_t now;
    now.year = 2025;
    now.month = 6;
    now.day = 1;
    now.hour = 12;
    set_now(now);

    const bool switched = use_self_test_files(true);

    if (check_true(test, "compass log: the self test's files in use", switched)) {
        unlink_own_file(compassLog.path());
        wrap_test_compass_log(test);
        wrap_test_compass_headings(test);
        unlink_own_file(compassLog.path());
    }

    use_self_test_files(false);
    Persistence.setHeadingReference(before);
    set_now(then);
}

/*
 * The navigator's own variation (todo 3.4): 3°W in 2020 with 6'E a year, 5 nm round 43N 93E. Within the radius it
 * is carried to mid 2025, 3 - 0.1 x 5.42 degrees west, and marked own; 6 nm off, the model's, as cleared again; the
 * time not set, none. The test's own setting, the navigator's put back as it was, and not saved
 */
static void test_own_variation(self_test_t *test) {
    const timepoint_t then = get_now();
    timepoint_t now;
    now.year = 2025;
    now.month = 6;
    now.day = 1;
    now.hour = 12;
    set_now(now);

    own_variation_t own;
    own.set = true;
    own.variation = -3;
    own.year = 2020;
    own.annualChange = 0.1;
    own.latitude = 43;
    own.longitude = 93;
    own.radius = 5;
    Persistence.setOwnVariation(own);

    const position_coords inside = position_at_lat_lon(43 + 4.9 / 60, 93);
    const position_coords outside = position_at_lat_lon(43 + 6.0 / 60, 93);
    variation_t found;
    magnetic_field_t field;
    const double carried = -3 + 0.1 * (decimal_year(now) - 2020);

    const bool foundInside = variation_found(inside, now, &found);
    check_true(test, "own variation: 4.9 nm off, the own, carried by the annual change",
               foundInside && found.own && fabs(found.degrees - carried) < 1e-9);

    char text[24];
    format_variation(text, sizeof(text), found);
    check_text(test, "own variation: as the rose writes it, marked own", text, "2.5°W own");

    const bool modelled = magneticModel.field(outside, now, &field);
    const bool foundOutside = variation_found(outside, now, &found);
    check_true(test, "own variation: 6 nm off, the model's", modelled && foundOutside && !found.own &&
               found.degrees == field.variation);

    timepoint_t unset;
    check_true(test, "own variation: the time not set, none", !variation_found(inside, unset, &found));

    Persistence.clearOwnVariation();
    const bool foundCleared = variation_found(inside, now, &found);
    check_true(test, "own variation cleared: automatic, the model's", foundCleared && !found.own);

    set_now(then);
}

void test_magnetic(self_test_t *test) {
    // The model's alone, whatever the navigator has set, but for the test of the own
    const own_variation_t own = Persistence.getOwnVariation();
    Persistence.clearOwnVariation();

    test_references(test);
    test_year_and_zones(test);
    test_headings(test);
    test_own_variation(test);
    test_curve(test);
    test_compass(test);
    test_body_observations(test);
    test_supersede(test);

    Persistence.setOwnVariation(own);
}
