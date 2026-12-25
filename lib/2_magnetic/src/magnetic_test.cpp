#include "magnetic_test.h"
#include "magnetic_model.h"
#include "headings.h"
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

    const bool converted = heading_to_true(100 - variation, place, &back);
    check_true(test, "headings magnetic: typed magnetic, made true again", converted && fabs(back - 100) < 1e-9);

    test_note(test, "a magnetic heading with no place: the ER1907 line is expected");
    check_true(test, "headings magnetic, no place: a typed heading refused", !heading_to_true(100, nowhere, &back));

    Persistence.setHeadingReference(before);
    set_now(then);
}

void test_magnetic(self_test_t *test) {
    test_references(test);
    test_year_and_zones(test);
    test_headings(test);
    test_supersede(test);
}
