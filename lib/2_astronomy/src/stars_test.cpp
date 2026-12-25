#include <stars_types.h>
#include <persistence.h>
#include <ephemeris_files.h>
#include <observation_files.h>
#include <index.h>
#include <body_index.h>
#include <stars_calc.h>
#include "stars_test.h"
#include "eclipse_calendar.h"
#include <file_check.h>
#include <self_test.h>
#include <vector.h>
#include <Arduino.h>
#include <logging.h>
#include <new>
#include <ram_files.h>
#include <esp_heap_caps.h>
#include <fcntl.h>
#include <unistd.h>

// ************** Shared by the astronomy tests

timepoint_t test_timepoint(const reference_time_t &time) {
    timepoint_t timepoint;
    timepoint.year = time.year;
    timepoint.month = time.month;
    timepoint.day = time.day;
    timepoint.hour = time.hour;
    timepoint.minute = time.minute;
    timepoint.second = time.second;

    return timepoint;
}

bool test_compute_almanac(const timepoint_t &time, const uint8_t body, almanac_t *almanac) {
    *almanac = almanac_t();
    step0_set_time_body(almanac, time, body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac->state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](almanac);
    }

    if (almanac->state != almanac_t::COMPLETE) {
        LOG_ERROR("ER1001", "Self test: the almanac of body %u could not be computed, state %d", (unsigned) body,
                  (int) almanac->state);
        return false;
    }

    return true;
}

double test_separation(const Vector3D &a, const Vector3D &b) {
    return atan2(norm(cross(a, b)), dot(a, b));
}

void test_describe(char *text, const size_t size, const uint8_t body, const reference_time_t &time) {
    snprintf(text, size, "%s %04u-%02u-%02u %02u:%02u:%02u", starNames.getName(body).buffer, (unsigned) time.year,
             (unsigned) time.month, (unsigned) time.day, (unsigned) time.hour, (unsigned) time.minute,
             (unsigned) time.second);
}


// ************** Almanac

// Arcseconds, the precision budget. Every body agrees within 0.03" on the copy of the card: the ephemeris coefficients
// are floats, and the stars are sampled once a year and interpolated in space
static constexpr double ALMANAC_TOLERANCE = 0.1;

almanac_t testAlmanac;

std::unique_ptr<observation_t> test_observation() {
    std::unique_ptr<observation_t> held(new (std::nothrow) observation_t());

    if (!held) {
        LOG_ERROR("ER1027", "Self test: no memory for an observation, %u bytes", (unsigned) sizeof(observation_t));
    }

    return held;
}

/*
 * Julian day numbers and dates, both ways: the span of the flash's planets is chosen in years and kept in day
 * numbers. That of 2026-01-01 is 2461042, where NaviMeris starts the flash set of 2026; leap days, and the century
 * years that are and are not leap years, come back as they went in
 */
static void test_calendar(self_test_t *test) {
    check_near(test, "the Julian day number of 2026-01-01, beginning at its noon", julian_day_number(2026, 1, 1),
               2461042, 0, "");

    static const uint32_t DATES[][3] = {
        { 2026, 1, 1 }, { 2025, 12, 31 }, { 2000, 2, 29 }, { 2000, 3, 1 }, { 1900, 2, 28 }, { 1900, 3, 1 },
        { 2024, 2, 29 }, { 2100, 12, 31 }, { 2035, 6, 15 },
    };
    uint32_t wrong = 0;

    for (const auto &date : DATES) {
        uint32_t year = 0;
        uint32_t month = 0;
        uint32_t day = 0;
        calendar_date_of(julian_day_number(date[0], date[1], date[2]), &year, &month, &day);
        wrong += year == date[0] && month == date[1] && day == date[2] ? 0 : 1;
    }

    check_near(test, "dates to Julian days and back, leap days and century years among them", wrong, 0, 0,
               " dates wrong");
    check_near(test, "the days of 2000, a leap year", julian_day_number(2001, 1, 1) - julian_day_number(2000, 1, 1), 366, 0,
               " days");
    check_near(test, "the days of 2100, not one", julian_day_number(2101, 1, 1) - julian_day_number(2100, 1, 1), 365, 0,
               " days");

    // Sights entered one after another: past midnight UTC the date goes on, at the end of a year too
    timepoint_t last;
    last.year = 2030;
    last.month = 12;
    last.day = 31;
    last.hour = 23;
    last.minute = 58;
    last.second = 40;
    bool nextDay = true;
    const timepoint_t later = time_of_day_after(last, 23, 59, 30, &nextDay);
    check_true(test, "a time after the last, the same date", !nextDay && later.day == 31 && later.minute == 59);
    const timepoint_t past = time_of_day_after(last, 0, 1, 15, &nextDay);
    check_true(test, "past midnight, the next date, the next year", nextDay && past.year == 2031 && past.month == 1 &&
                     past.day == 1 && past.hour == 0 && past.minute == 1 && past.second == 15);
    const timepoint_t earlier = time_of_day_after(last, 23, 50, 0, &nextDay);
    check_true(test, "a little before the last, corrected, the same date", !nextDay && earlier.day == 31);
}

void test_almanac(self_test_t *test) {
    char name[64];

    for (size_t i = 0; i < ALMANAC_REFERENCE_COUNT; i++) {
        const almanac_reference_t &reference = ALMANAC_REFERENCES[i];
        test_describe(name, sizeof(name), reference.body, reference.time);

        const bool computed = test_compute_almanac(test_timepoint(reference.time), reference.body, &testAlmanac);

        if (!computed) {
            check_true(test, name, false);
            continue;
        }

        const double rightAscension = reference.rightAscension * 15 * DEG_TO_RAD;
        const double declination = reference.declination * DEG_TO_RAD;
        const Vector3D expected = {
            .x = cos(declination) * cos(rightAscension),
            .y = cos(declination) * sin(rightAscension),
            .z = sin(declination)
        };

        const double separation = test_separation(testAlmanac.step9.directionIcrs, expected) / ARCSECONDS_TO_RADIANS;
        check_near(test, name, separation, 0, ALMANAC_TOLERANCE, "\"");
    }

    test_calendar(test);
}


// ************** Files

// The solar system bodies in use, by name, as in the solar catalogue
static const struct {
    uint8_t body;
    const char *name;
} SOLAR_NAMES[] = {
    { SOLAR_SUN, "Sun" }, { SOLAR_VENUS, "Venus" }, { SOLAR_MOON, "Moon" }, { SOLAR_MARS, "Mars" },
    { SOLAR_JUPITER, "Jupiter" }, { SOLAR_SATURN, "Saturn" },
};

void test_files(self_test_t *test) {
    const file_check_counts_t counts = check_files();

    test_note(test, "%d files OK, %d absent, %d bad; the details are in the STATUS and ER lines above", counts.ok,
              counts.absent, counts.bad);
    // The background information is read through by Background check alone, as it takes long (the user, 2026-12-18);
    // here its records are sampled, in the lights' tests
    test_note(test, "the background information not read through here: Device > Health > Background check");
    test_note(test, "the data files in %u copies each: %u on the card, %u in flash; their headers alone in %u on the "
              "card, %u in flash", (unsigned) DATA_COPIES, (unsigned) DATA_SET_SD_COPIES,
              (unsigned) DATA_SET_FLASH_COPIES, (unsigned) DATA_SET_SD_HEADER_COPIES,
              (unsigned) DATA_SET_FLASH_HEADER_COPIES);
    check_true(test, "every copy and header copy of every data file present and whole", counts.copiesBad == 0);
    check_true(test, "the body index and the persistence record whole",
               counts.bad - counts.workingBad - counts.copiesBad == 0);

    if (counts.workingBad > 0) {
        test_note(test, "%d working files bad, such as from before a change of layout: started over when next used",
                  counts.workingBad);
    }

    char name[64];
    uint32_t wrong = 0;

    for (size_t i = 0; i < REFERENCE_STAR_COUNT; i++) {
        const file_string actual = starNames.getName(STAR(i));

        if (strcmp(actual.buffer, REFERENCE_STAR_NAMES[i]) != 0) {
            snprintf(name, sizeof(name), "name of star %u", (unsigned) i);
            check_text(test, name, actual.buffer, REFERENCE_STAR_NAMES[i]);
            wrong++;
        }
    }

    snprintf(name, sizeof(name), "the %u star names, in the order of the references", (unsigned) REFERENCE_STAR_COUNT);
    check_true(test, name, wrong == 0);

    for (const auto &solar : SOLAR_NAMES) {
        snprintf(name, sizeof(name), "name of solar system body %u", (unsigned) solar.body);
        check_text(test, name, starNames.getName(solar.body).buffer, solar.name);
    }
}


// ************** Body index rebuild

// The self test's own body index, in its folder (SELF_TEST_FOLDER): the navigator's index is not touched
static const char *TEST_BODY_INDEX = "/sd/navi/test/body.idx";

// The index header is the first 7 bytes, vertex 0 follows it
static constexpr off_t INDEX_HEADER_BYTE = 1;
static constexpr off_t INDEX_VERTEX_0_BYTE = IndexHeader::bufferLength + 4;

static bool wrap_damage_byte(const int fileDescriptor, const off_t position) {
    uint8_t byte = 0;

    const off_t foundPosition = lseek(fileDescriptor, position, SEEK_SET);

    if (foundPosition != position) {
        LOG_ERROR("ER1006", "Self test: could not go to byte %ld to damage it", (long) position);
        return false;
    }

    const ssize_t bytesRead = read(fileDescriptor, &byte, 1);

    if (bytesRead != 1) {
        LOG_ERROR("ER1007", "Self test: could not read byte %ld to damage it", (long) position);
        return false;
    }

    const off_t foundAgain = lseek(fileDescriptor, position, SEEK_SET);

    if (foundAgain != position) {
        LOG_ERROR("ER1008", "Self test: could not go back to byte %ld to damage it", (long) position);
        return false;
    }

    const uint8_t damaged = byte ^ 0xFF;
    const ssize_t bytesWritten = write(fileDescriptor, &damaged, 1);

    if (bytesWritten != 1) {
        LOG_ERROR("ER1009", "Self test: could not write damaged byte %ld", (long) position);
        return false;
    }

    return true;
}

// Flips every bit of one byte of a file, so the record holding it fails its checksum. False if that could not be done
static bool damage_byte(const char *path, const off_t position) {
    const int fileDescriptor = open(path, O_RDWR);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER1010", "Self test: %s could not be opened to damage it", path);
        return false;
    }

    const bool damaged = wrap_damage_byte(fileDescriptor, position);
    close(fileDescriptor);

    return damaged;
}

static file_string test_file_string(const char *text) {
    file_string result;
    strncpy(result.buffer, text, FILE_STRING_LENGTH);

    return result;
}

// Whether looking the name up gives the body first
static bool finds_body(BodyIndexFile &index, const char *name, const uint8_t body) {
    const index_result_t result = index.lookup(test_file_string(name));

    return result.count > 0 && result.results[0] == body;
}

// Opens the test index, which the body index rebuilds when it is missing or damaged, and checks the result: every line
// sound (so no damage is left), complete, and every body found by its name
static void check_rebuilt_index(self_test_t *test, const char *how) {
    char name[96];

    BodyIndexFile index = BodyIndexFile(TEST_BODY_INDEX);
    index.initialise();

    snprintf(name, sizeof(name), "%s: index opens", how);

    if (!check_true(test, name, index.getState() == RecordState::Synced)) {
        return;
    }

    uint32_t matchCount = 0;
    const file_check_t contents = check_index_file("Test body index", TEST_BODY_INDEX, &matchCount);

    snprintf(name, sizeof(name), "%s: every line of the index sound", how);
    check_true(test, name, contents == FILE_CHECK_OK);

    snprintf(name, sizeof(name), "%s: one name for every body in the catalogues", how);
    check_near(test, name, matchCount, BodyIndex.countCatalogueBodies(), 0, " names");

    uint32_t missing = 0;

    for (size_t i = 0; i < REFERENCE_STAR_COUNT; i++) {
        const bool found = finds_body(index, REFERENCE_STAR_NAMES[i], STAR(i));

        if (!found) {
            snprintf(name, sizeof(name), "%s: star %u found by name, %s", how, (unsigned) i, REFERENCE_STAR_NAMES[i]);
            check_true(test, name, false);
            missing++;
        }
    }

    for (const auto &solar : SOLAR_NAMES) {
        const bool found = finds_body(index, solar.name, solar.body);

        if (!found) {
            snprintf(name, sizeof(name), "%s: %s found by name", how, solar.name);
            check_true(test, name, false);
            missing++;
        }
    }

    snprintf(name, sizeof(name), "%s: the %u stars and %u solar system bodies found by name", how,
             (unsigned) REFERENCE_STAR_COUNT, (unsigned) (sizeof(SOLAR_NAMES) / sizeof(SOLAR_NAMES[0])));
    check_true(test, name, missing == 0);
}

static bool files_same(const char *pathA, const char *pathB);
static bool copy_file(const char *from, const char *to, size_t length);

// Where the index built in memory is kept aside, to compare with the one built in place
static const char *TEST_BODY_INDEX_ASIDE = "/sd/navi/test/body-in-memory.idx";

// What the heap must hold beyond the body index built in memory, before the self test warns
static constexpr double HEAP_MARGIN_KB = 8;

static void wrap_test_body_index_rebuild(self_test_t *test) {
    // Missing: built from nothing
    unlink(TEST_BODY_INDEX);
    check_rebuilt_index(test, "missing");

    // A damaged header, then a damaged vertex 0: the two records the index checks when it opens
    const bool headerDamaged = damage_byte(TEST_BODY_INDEX, INDEX_HEADER_BYTE);

    if (check_true(test, "header damaged on purpose", headerDamaged)) {
        check_rebuilt_index(test, "damaged header");
    }

    const bool vertexDamaged = damage_byte(TEST_BODY_INDEX, INDEX_VERTEX_0_BYTE);

    if (check_true(test, "vertex 0 damaged on purpose", vertexDamaged)) {
        check_rebuilt_index(test, "damaged vertex 0");
    }

    // Built in its file, as when there is no memory to build it in, as an index too large would be
    const bool aside = copy_file(TEST_BODY_INDEX, TEST_BODY_INDEX_ASIDE, SIZE_MAX);
    unlink(TEST_BODY_INDEX);
    ram_files_refuse(true);
    check_rebuilt_index(test, "built in place, no memory to build in");
    ram_files_refuse(false);
    check_true(test, "built in place: the same bytes as built in memory",
               aside && files_same(TEST_BODY_INDEX, TEST_BODY_INDEX_ASIDE));
    unlink(TEST_BODY_INDEX_ASIDE);

    // The margin: the heap holds the index built in memory, in blocks of 4 KB, with room to spare. Without it the
    // index is built in place, in the flash in minutes; a 5 KB static once ate all but a few hundred bytes (2026-12-17)
    const int fd = open(TEST_BODY_INDEX, O_RDONLY);
    const off_t length = fd >= 0 ? lseek(fd, 0, SEEK_END) : -1;
    const bool sized = length >= 0;
    const double neededKb = 4.0 * (double) ((length + 4095) / 4096);

    if (fd >= 0) {
        close(fd);
    }

    const double freeKb = heap_caps_get_free_size(MALLOC_CAP_8BIT) / 1024.0;
    test_note(test, "the heap %.1f KB free, the body index takes %.0f KB in memory", freeKb, neededKb);
    check_at_least(test, "the heap: room for the body index in memory, and 8 KB to spare",
                   sized ? freeKb - neededKb : NAN, HEAP_MARGIN_KB, " KB");

    // In the flash, where built in place it took 218 s (LittleFS rewrites the rest of a file for every change in its
    // middle): built in memory, written out in a row
    static const char *FLASH_TEST_BODY_INDEX = "/flash/navi/test/body.idx";

    if (file_exists(FLASH_TEST_BODY_INDEX)) {
        unlink(FLASH_TEST_BODY_INDEX);
    }

    const unsigned long started = millis();
    BodyIndexFile flashIndex = BodyIndexFile(FLASH_TEST_BODY_INDEX);
    flashIndex.initialise();
    const double seconds = (millis() - started) / 1000.0;

    check_true(test, "in the flash: built, one name for every body in the catalogues",
               flashIndex.getState() == RecordState::Synced &&
               flashIndex.getMatchCount() == BodyIndex.countCatalogueBodies());
    check_at_most(test, "in the flash: built in seconds, not minutes", seconds, 10, " s");
    unlink(FLASH_TEST_BODY_INDEX);
}

void test_body_index_rebuild(self_test_t *test) {
    // Makes the self test's folder if there is none
    const bool switched = use_self_test_files(true);

    if (!check_true(test, "the self test's folder in use", switched)) {
        return;
    }

    test_note(test, "body index rebuilt in %s from the catalogues; the navigator's index is not touched",
              TEST_BODY_INDEX);
    wrap_test_body_index_rebuild(test);

    use_self_test_files(false);
}


// ************** Data copies

// The star damaged in the test copies; one byte of its name
static constexpr uint8_t DAMAGED_STAR = 5;
static constexpr off_t DAMAGED_STAR_BYTE =
    StarCatalogueHeader::bufferLength + DAMAGED_STAR * StarCatalogueRecord::bufferLength + 3;

// A byte of the header, so that it fails its checksum
static constexpr off_t CATALOGUE_HEADER_BYTE = 1;

static bool wrap_copy_file(const int from, const int to, size_t length) {
    uint8_t buffer[256];

    while (true) {
        const ssize_t bytesRead = read(from, buffer, length < sizeof(buffer) ? length : sizeof(buffer));

        if (bytesRead < 0) {
            LOG_ERROR("ER1011", "Self test: a file to copy could not be read");
            return false;
        }

        if (bytesRead == 0) {
            return true;
        }

        const ssize_t bytesWritten = write(to, buffer, bytesRead);

        if (bytesWritten != bytesRead) {
            LOG_ERROR("ER1012", "Self test: a copy could not be written");
            return false;
        }

        length -= bytesRead;
    }
}

// A test fixture, byte for byte: the test copies are of the same set, at the same places. length: the first bytes
// only, such as the header alone
static bool copy_file(const char *from, const char *to, const size_t length = SIZE_MAX) {
    const int fromDescriptor = open(from, O_RDONLY);

    if (fromDescriptor < 0) {
        LOG_ERROR("ER1013", "Self test: %s could not be opened to copy", from);
        return false;
    }

    const int toDescriptor = open(to, O_WRONLY | O_CREAT | O_TRUNC);

    if (toDescriptor < 0) {
        close(fromDescriptor);
        LOG_ERROR("ER1014", "Self test: %s could not be made", to);
        return false;
    }

    const bool copied = wrap_copy_file(fromDescriptor, toDescriptor, length);
    close(toDescriptor);
    close(fromDescriptor);

    return copied;
}

// The star catalogue in the navigator's first copy that has one, into path; before switching to the test's files
static bool navigator_star_catalogue(char *path, const size_t size) {
    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        const bool pathMade = data_copy_path(copy, FILE_NAME_STAR_CATALOGUE, path, size);

        if (pathMade && file_exists(path)) {
            return true;
        }
    }

    return false;
}

// A data file into every copy of the self test's, and its header into every header copy
static bool make_test_copies(const char *file, const char *source, const size_t headerSize) {
    char path[DATA_PATH_LENGTH];

    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        const bool pathMade = data_copy_path(copy, file, path, sizeof(path));
        const bool copied = pathMade && copy_file(source, path);

        if (!copied) {
            return false;
        }

        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            const bool headerPathMade = data_header_copy_path(copy, number, file, path, sizeof(path));
            const bool headerCopied = headerPathMade && copy_file(source, path, headerSize);

            if (!headerCopied) {
                return false;
            }
        }
    }

    return true;
}

// Every reference star by its name, except leftOut; true if all are right
static bool star_names_right(const uint8_t leftOut = STAR_INVALID) {
    uint32_t wrong = 0;

    for (size_t i = 0; i < REFERENCE_STAR_COUNT; i++) {
        const bool right = i == leftOut || strcmp(starNames.getName(STAR(i)).buffer, REFERENCE_STAR_NAMES[i]) == 0;
        wrong += right ? 0 : 1;
    }

    return wrong == 0;
}

// The copy a transient misread is planted in: the read again mends its damaged star, once
static char transientPath[DATA_PATH_LENGTH] = "";
static bool transientMended = false;

static void mend_transient(const char *path) {
    if (transientMended || strcmp(path, transientPath) != 0) {
        return;
    }

    // Flipped again, the byte is as it was
    transientMended = damage_byte(path, DAMAGED_STAR_BYTE);
}

static bool damage_test_copy(const uint8_t copy, const off_t position) {
    char path[DATA_PATH_LENGTH];
    const bool pathMade = data_copy_path(copy, FILE_NAME_STAR_CATALOGUE, path, sizeof(path));

    return pathMade && damage_byte(path, position);
}

static void wrap_test_data_copies(self_test_t *test, const char *source) {
    char name[96];
    char path[DATA_PATH_LENGTH];
    const uint8_t last = DATA_COPIES - 1;

    const bool made = make_test_copies(FILE_NAME_STAR_CATALOGUE, source, StarCatalogueHeader::bufferLength);

    if (!check_true(test, "the star catalogue copied into the self test's copies", made)) {
        return;
    }

    test_note(test, "%u copies of the star catalogue in %s, damaged on purpose: the ER11 lines are expected",
              (unsigned) DATA_COPIES, SELF_TEST_FOLDER);
    check_true(test, "every copy sound: every star by its name", star_names_right());

    // A transient misread: the star damaged in copy 1, and mended on disk between the first read and the read again,
    // while the copy is still open. Read sound from copy 1 only if the read again reaches the card
    const uint32_t firstBefore = starNames.firstReadsFailed();
    const uint32_t againBefore = starNames.readsAgainFailed();
    const bool transientPlanted = data_copy_path(0, FILE_NAME_STAR_CATALOGUE, transientPath, sizeof(transientPath)) &&
                                  damage_test_copy(0, DAMAGED_STAR_BYTE);
    transientMended = false;

    if (check_true(test, "a transient misread planted in copy 1", transientPlanted)) {
        set_data_read_again_hook(mend_transient);
        const bool namesRight = star_names_right();
        set_data_read_again_hook(nullptr);

        check_true(test, "a transient misread: every star by its name", namesRight);
        check_true(test, "a transient misread: mended between the reads", transientMended);
        check_near(test, "a transient misread: one first read failed", starNames.firstReadsFailed() - firstBefore, 1,
                   0, " records");
        check_near(test, "a transient misread: sound when read again from copy 1",
                   starNames.readsAgainFailed() - againBefore, 0, 0, " records");
    }

    // A damaged record: not sound when read again either, read from the next copy, and counted
    const uint32_t failedBefore = starNames.readsAgainFailed();
    const bool recordDamaged = damage_test_copy(0, DAMAGED_STAR_BYTE);

    if (check_true(test, "a star damaged in copy 1", recordDamaged)) {
        check_true(test, "a star damaged in copy 1: every star by its name, that one from copy 2", star_names_right());
        check_near(test, "a star damaged in copy 1: counted once", starNames.readsAgainFailed() - failedBefore, 1, 0,
                   " records");
    }

    // A missing copy
    const bool pathMade = data_copy_path(0, FILE_NAME_STAR_CATALOGUE, path, sizeof(path));
    const bool removed = pathMade && unlink(path) == 0;

    if (check_true(test, "copy 1 removed", removed)) {
        check_true(test, "copy 1 missing: every star by its name", star_names_right());
    }

    // Damaged headers in every copy but the last
    uint32_t headersDamaged = 0;

    for (uint8_t copy = 1; copy < last; copy++) {
        headersDamaged += damage_test_copy(copy, CATALOGUE_HEADER_BYTE) ? 1 : 0;
    }

    snprintf(name, sizeof(name), "copy 1 missing, the headers of copies 2 to %u damaged: every star from copy %u",
             (unsigned) last, (unsigned) last + 1);

    if (check_true(test, "headers damaged", headersDamaged == last - 1)) {
        check_true(test, name, star_names_right());
    }

    // The last copy's header damaged as well: taken from its set's header copy, where it has one
    const bool lastHeaderDamaged = data_header_copies(last) > 0 && damage_test_copy(last, CATALOGUE_HEADER_BYTE);
    snprintf(name, sizeof(name), "the header of copy %u damaged too: every star, the header from a header copy",
             (unsigned) last + 1);

    if (data_header_copies(last) > 0 && check_true(test, "the last copy's header damaged", lastHeaderDamaged)) {
        check_true(test, name, star_names_right());
    }

    // The star damaged in the last copy as well: in no copy, and only that star lost
    const bool lastDamaged = damage_test_copy(last, DAMAGED_STAR_BYTE);

    if (check_true(test, "the star damaged in the last copy too", lastDamaged)) {
        check_text(test, "a star in no copy: no name", starNames.getName(STAR(DAMAGED_STAR)).buffer, "?");
        check_true(test, "a star in no copy: every other star by its name", star_names_right(DAMAGED_STAR));
    }
}

void test_data_copies(self_test_t *test) {
    char source[DATA_PATH_LENGTH];

    if (!check_true(test, "at least two copies of the data files", DATA_COPIES >= 2)) {
        return;
    }

    const bool found = navigator_star_catalogue(source, sizeof(source));

    if (!check_true(test, "a star catalogue to make the test copies from", found)) {
        return;
    }

    // Makes the self test's folders if there are none
    const bool switched = use_test_data_copies(true);

    if (!check_true(test, "the self test's data copies in use", switched)) {
        return;
    }

    wrap_test_data_copies(test, source);

    use_test_data_copies(false);
}


// ************** Misplaced records

// A small planet file of the self test's, made from the navigator's: every body, the first days of the span
static const char *TEST_PLANETS = "/sd/navi/test/misplaced-solar.bin";
static constexpr uint16_t TEST_DAYS = 10;

// The moon moves most in a day; a day of another lies furthest from where it belongs
static constexpr uint8_t MOVED_BODY = SOLAR_INDEX(SOLAR_MOON);
static constexpr uint16_t MOVED_DAY = 5;

// The layouts have getters only, so the test sets the fields itself, by the offsets of the definitions, and checks
// them with the getters: a change of the definitions fails the test instead of making a wrong file
class TestPlanetsHeader : public PlanetsHeader {
public:
    bool make(const uint32_t julianStart, const uint16_t numDays) {
        reset();
        setByte(0, FILE_TYPE_SOLAR_EPHEMERIS);
        setInteger(1, julianStart);
        setShort(5, numDays);

        return getFileType() == FILE_TYPE_SOLAR_EPHEMERIS && getJulianStart() == julianStart &&
               getNumDays() == numDays;
    }

    void write(const int fileDescriptor) {
        setFileDescriptor(fileDescriptor);
        save();
    }
};

class TestPlanetsRecord : public PlanetsRecord {
public:
    explicit TestPlanetsRecord(PlanetsHeader &header) : PlanetsRecord(header) { }

    // Gives the record another place: its key fields, which its index comes from
    bool moveTo(const uint8_t body, const uint16_t day) {
        updateByte(0, body);
        updateShort(1, day);

        return getBodyIndex() == body && getDayOffset() == day;
    }

    // Saved where its key fields and the header put it
    void write(const int fileDescriptor) {
        setFileDescriptor(fileDescriptor);
        save();
    }

    uint32_t index() const {
        return getIndex();
    }
};

static TestPlanetsHeader testPlanetsHeader;
static TestPlanetsRecord testPlanetsRecord(testPlanetsHeader);

// A data file in the navigator's first copy that has it, into path
static bool navigator_data_file(const char *file, char *path, const size_t size) {
    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        const bool pathMade = data_copy_path(copy, file, path, size);

        if (pathMade && file_exists(path)) {
            return true;
        }
    }

    return false;
}

/*
 * Every record of days days from firstDay, read from the source and saved into the test file. A record is read under
 * the source's header, which the header record is set to, and saved under the test file's, given its place there by
 * its key fields (placeAt): the same record, rebased, as repair rebases a record from one copy into another
 */
static bool wrap_make_planet_file(const int from, const int to, const uint16_t firstDay, const uint16_t days) {
    PlanetsHeader source;
    source.setFileDescriptor(from);
    source.reset();
    source.read();

    if (source.getState() != RecordState::Synced || source.getNumDays() < firstDay + days) {
        LOG_ERROR("ER1016", "Self test: the planet file to make a test file from has no sound header of %u days",
                  (unsigned) (firstDay + days));
        return false;
    }

    for (uint8_t body = 0; body < EPHEMERIS_BODIES; body++) {
        for (uint16_t day = 0; day < days; day++) {
            const bool sourceSet = testPlanetsHeader.make(source.getJulianStart(), source.getNumDays());

            testPlanetsRecord.setFileDescriptor(from);
            testPlanetsRecord.reset();
            testPlanetsRecord.readAt((uint32_t) body * source.getNumDays() + firstDay + day);

            const bool read = testPlanetsRecord.getState() == RecordState::Synced;
            const bool testSet = testPlanetsHeader.make(source.getJulianStart() + firstDay, days);

            if (!sourceSet || !read || !testSet) {
                LOG_ERROR("ER1017", "Self test: body %u, day %u could not be read for a test planet file",
                          (unsigned) body, (unsigned) day);
                return false;
            }

            testPlanetsRecord.placeAt((uint32_t) body * days + day);

            // Pointed at the test file, the record is no longer known to be there: Updated, so saving writes it
            testPlanetsRecord.write(to);

            if (testPlanetsRecord.getState() != RecordState::Synced) {
                LOG_ERROR("ER1018", "Self test: body %u, day %u could not be written to the test planet file",
                          (unsigned) body, (unsigned) day);
                return false;
            }
        }
    }

    testPlanetsHeader.write(to);

    return testPlanetsHeader.getState() == RecordState::Synced;
}

static bool make_planet_file(const char *source, const char *path, const uint16_t firstDay, const uint16_t days) {
    const int from = open(source, O_RDONLY);

    if (from < 0) {
        LOG_ERROR("ER1019", "Self test: %s could not be opened to make a test planet file", source);
        return false;
    }

    const int to = open(path, O_RDWR | O_CREAT | O_TRUNC, 0666);

    if (to < 0) {
        close(from);
        LOG_ERROR("ER1020", "Self test: %s could not be made", path);
        return false;
    }

    const bool made = wrap_make_planet_file(from, to, firstDay, days);
    close(to);
    close(from);

    return made;
}

static bool make_test_planets(const char *source) {
    return make_planet_file(source, TEST_PLANETS, 0, TEST_DAYS);
}

/*
 * Reads the record at index from a planet file and saves it with other key fields, so that it lands where they put
 * it. False if that could not be done. The test header must hold the file's header
 */
static bool move_record(const char *path, const uint32_t index, const uint8_t body, const uint16_t day,
                        uint32_t *landed) {
    const int fileDescriptor = open(path, O_RDWR);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER1021", "Self test: %s could not be opened to move a record", path);
        return false;
    }

    testPlanetsRecord.setFileDescriptor(fileDescriptor);
    testPlanetsRecord.reset();
    testPlanetsRecord.readAt(index);

    const bool read = testPlanetsRecord.getState() == RecordState::Synced;
    const bool moved = read && testPlanetsRecord.moveTo(body, day);

    if (moved) {
        *landed = testPlanetsRecord.index();
        testPlanetsRecord.write(fileDescriptor);
    }

    close(fileDescriptor);

    return moved && testPlanetsRecord.getState() == RecordState::Synced;
}

static bool move_test_record(const uint32_t index, const uint8_t body, const uint16_t day, uint32_t *landed) {
    return move_record(TEST_PLANETS, index, body, day, landed);
}

// Whether the record at index of the test file is read sound: at its index, its key fields within their bounds
static bool test_record_sound(const uint32_t index) {
    const int fileDescriptor = open(TEST_PLANETS, O_RDONLY);

    if (fileDescriptor < 0) {
        return false;
    }

    testPlanetsRecord.setFileDescriptor(fileDescriptor);
    testPlanetsRecord.reset();
    testPlanetsRecord.readAt(index);
    close(fileDescriptor);

    return testPlanetsRecord.getState() == RecordState::Synced;
}

static file_check_t check_test_planets(uint32_t *joinsBroken) {
    return check_planet_file("Test planet file", TEST_PLANETS, joinsBroken);
}

static void wrap_test_misplaced_records(self_test_t *test, const char *source) {
    char name[128];
    const uint32_t movedPlace = (uint32_t) MOVED_BODY * TEST_DAYS + MOVED_DAY;

    const bool made = make_test_planets(source);

    if (!check_true(test, "a test planet file made, every record rebased into it", made)) {
        return;
    }

    uint32_t madeBroken = 0;
    check_true(test, "the test planet file: every line sound, and every day beginning where the day before ends",
               check_test_planets(&madeBroken) == FILE_CHECK_OK);

    test_note(test, "records moved on purpose in %s: the ER0103, ER0536 and ER0538 lines are expected", TEST_PLANETS);

    // A day of another day: the series of the next day, with the key fields of this one. Sound, at its own index
    uint32_t landed = 0;
    const bool dayMoved = move_test_record(movedPlace + 1, MOVED_BODY, MOVED_DAY, &landed);
    snprintf(name, sizeof(name), "body %u, day %u holding the series of day %u", (unsigned) MOVED_BODY,
             (unsigned) MOVED_DAY, (unsigned) MOVED_DAY + 1);

    if (check_true(test, name, dayMoved && landed == movedPlace)) {
        uint32_t broken = 0;
        const file_check_t result = check_test_planets(&broken);

        check_true(test, "a day of another day: read sound, at its own index", test_record_sound(movedPlace));
        check_true(test, "a day of another day: found by the joins", result == FILE_CHECK_BAD && broken > 0);
    }

    // A day beyond its bound: body MOVED_BODY - 1, day TEST_DAYS + 2 has the index of body MOVED_BODY, day 2
    const uint32_t strayPlace = (uint32_t) MOVED_BODY * TEST_DAYS + 2;
    const bool remade = make_test_planets(source);
    const bool strayed = remade && move_test_record(strayPlace, MOVED_BODY - 1, TEST_DAYS + 2, &landed);
    snprintf(name, sizeof(name), "body %u, day %u written: the index of body %u, day 2", (unsigned) MOVED_BODY - 1,
             (unsigned) TEST_DAYS + 2, (unsigned) MOVED_BODY);

    if (check_true(test, name, strayed && landed == strayPlace)) {
        check_true(test, "a day beyond its bound: not read, though its index is right", !test_record_sound(strayPlace));
    }

    unlink(TEST_PLANETS);
}

void test_misplaced_records(self_test_t *test) {
    char source[DATA_PATH_LENGTH];

    const bool found = navigator_data_file(FILE_NAME_SOLAR_EPHEMERIS, source, sizeof(source));

    if (!check_true(test, "a planet file to make the test file from", found)) {
        return;
    }

    // Makes the self test's folder if there is none
    const bool folderMade = use_self_test_files(true);
    use_self_test_files(false);

    if (!check_true(test, "the self test's folder", folderMade)) {
        return;
    }

    wrap_test_misplaced_records(test, source);
}

// A record's position, in 64 bits: the last records a file position reaches are found, the next refused, and an index
// whose product with the length wraps 32 bits is refused rather than taken for a small position
void test_record_positions(self_test_t *test) {
    typedef FileRecord<PlanetsRecord::bufferLength, PlanetsHeader::bufferLength> planet_line_t;
    const uint64_t reach = ((uint64_t) 1 << (8 * sizeof(off_t) - 1)) - 1;
    const uint64_t last = (reach - PlanetsHeader::bufferLength) / PlanetsRecord::bufferLength - 1;
    off_t position = 0;

    check_true(test, "record positions: the first record at the header's end",
               planet_line_t::positionAt(0, &position) && position == (off_t) PlanetsHeader::bufferLength);
    check_true(test, "record positions: the last record a file position reaches found",
               planet_line_t::positionAt((uint32_t) last, &position));
    check_true(test, "record positions: the next refused", !planet_line_t::positionAt((uint32_t) last + 1, &position));
    check_true(test, "record positions: an index that wraps 32 bits refused",
               !planet_line_t::positionAt(UINT32_MAX, &position));
}


// ************** File repair

// The planet test copies: the card's set over REPAIR_SD_DAYS days from the start of the navigator's, the flash set's
// over REPAIR_FLASH_DAYS from REPAIR_FLASH_FIRST_DAY, so that its records are rebased when repaired from the card's
static constexpr uint16_t REPAIR_SD_DAYS = 20;
static constexpr uint16_t REPAIR_FLASH_FIRST_DAY = 5;
static constexpr uint16_t REPAIR_FLASH_DAYS = 10;
static const char *PRISTINE_FLASH_PLANETS = "/sd/navi/test/pristine-flash-solar.bin";

// A moon record of the flash set's planet copy, damaged in its coefficients
static constexpr off_t FLASH_PLANET_BYTE =
    PlanetsHeader::bufferLength + ((off_t) SOLAR_INDEX(SOLAR_MOON) * REPAIR_FLASH_DAYS + 2) * PlanetsRecord::bufferLength
    + 10;

// Whether two files hold the same bytes
static bool wrap_files_same(const int a, const int b) {
    uint8_t bufferA[128];
    uint8_t bufferB[128];

    while (true) {
        const ssize_t readA = read(a, bufferA, sizeof(bufferA));
        const ssize_t readB = read(b, bufferB, sizeof(bufferB));

        if (readA != readB || readA < 0) {
            return false;
        }

        if (readA == 0) {
            return true;
        }

        if (memcmp(bufferA, bufferB, readA) != 0) {
            return false;
        }
    }
}

static bool files_same(const char *pathA, const char *pathB) {
    const int a = open(pathA, O_RDONLY);
    const int b = open(pathB, O_RDONLY);
    const bool same = a >= 0 && b >= 0 && wrap_files_same(a, b);

    if (a >= 0) {
        close(a);
    }

    if (b >= 0) {
        close(b);
    }

    return same;
}

// The planet file into the self test's copies: each set its own span, and the flash set's header copies
static bool make_test_planet_copies(const char *source) {
    char path[DATA_PATH_LENGTH];
    bool made = true;

    for (uint8_t copy = 0; copy < DATA_COPIES && made; copy++) {
        const bool onCard = copy < DATA_SET_SD_COPIES;
        made = data_copy_path(copy, FILE_NAME_SOLAR_EPHEMERIS, path, sizeof(path)) &&
               make_planet_file(source, path, onCard ? 0 : REPAIR_FLASH_FIRST_DAY,
                                onCard ? REPAIR_SD_DAYS : REPAIR_FLASH_DAYS);

        for (uint8_t number = 0; number < data_header_copies(copy) && made; number++) {
            char headerPath[DATA_PATH_LENGTH];
            made = data_header_copy_path(copy, number, FILE_NAME_SOLAR_EPHEMERIS, headerPath, sizeof(headerPath)) &&
                   copy_file(path, headerPath, PlanetsHeader::bufferLength);
        }
    }

    // The flash set's copy as made, to compare the repaired one with
    const bool pristineMade = made && data_copy_path(DATA_SET_SD_COPIES, FILE_NAME_SOLAR_EPHEMERIS, path, sizeof(path))
                              && copy_file(path, PRISTINE_FLASH_PLANETS);

    return made && pristineMade;
}

static bool make_repair_copies() {
    char source[DATA_PATH_LENGTH];
    char planets[DATA_PATH_LENGTH];
    char positions[DATA_PATH_LENGTH];
    char solar[DATA_PATH_LENGTH];
    char eclipses[DATA_PATH_LENGTH];
    char magnetic[DATA_PATH_LENGTH];

    // The navigator's files, found before switching to the test's copies
    const bool found = navigator_data_file(FILE_NAME_STAR_CATALOGUE, source, sizeof(source)) &&
                       navigator_data_file(FILE_NAME_SOLAR_EPHEMERIS, planets, sizeof(planets)) &&
                       navigator_data_file(FILE_NAME_STAR_POSITIONS, positions, sizeof(positions)) &&
                       navigator_data_file(FILE_NAME_SOLAR_CATALOGUE, solar, sizeof(solar)) &&
                       navigator_data_file(FILE_NAME_JUPITER_ECLIPSES, eclipses, sizeof(eclipses)) &&
                       navigator_data_file(FILE_NAME_MAGNETIC_MODEL, magnetic, sizeof(magnetic));

    if (!found) {
        LOG_ERROR("ER1022", "Self test: the navigator's data files to make the repair test's copies from");
        return false;
    }

    const bool switched = use_test_data_copies(true);

    return switched &&
           make_test_copies(FILE_NAME_STAR_CATALOGUE, source, StarCatalogueHeader::bufferLength) &&
           make_test_copies(FILE_NAME_STAR_POSITIONS, positions, StarPositionsHeader::bufferLength) &&
           make_test_copies(FILE_NAME_SOLAR_CATALOGUE, solar, SolarCatalogHeader::bufferLength) &&
           make_test_copies(FILE_NAME_JUPITER_ECLIPSES, eclipses, EclipsesHeader::bufferLength) &&
           make_test_copies(FILE_NAME_MAGNETIC_MODEL, magnetic, MAGNETIC_MODEL_HEADER_SIZE) &&
           make_test_planet_copies(planets);
}

// The header of a planet file into the test header, for moving its records
static bool read_test_planets_header(const char *path) {
    const int fileDescriptor = open(path, O_RDONLY);

    if (fileDescriptor < 0) {
        return false;
    }

    testPlanetsHeader.setFileDescriptor(fileDescriptor);
    testPlanetsHeader.reset();
    testPlanetsHeader.read();
    close(fileDescriptor);

    return testPlanetsHeader.getState() == RecordState::Synced;
}

// The damage the repair test plants, each in its own copy; a header copy damaged where the flash set has one
static uint32_t damage_repair_copies(uint32_t *headerCopiesDamaged) {
    char path[DATA_PATH_LENGTH];
    uint32_t damaged = 0;
    const uint8_t flash = DATA_SET_SD_COPIES;

    // A record
    damaged += damage_test_copy(0, DAMAGED_STAR_BYTE) ? 1 : 0;

    // A copy missing
    damaged += data_copy_path(1, FILE_NAME_STAR_POSITIONS, path, sizeof(path)) && unlink(path) == 0 ? 1 : 0;

    // A header
    damaged += data_copy_path(1, FILE_NAME_SOLAR_EPHEMERIS, path, sizeof(path)) &&
               damage_byte(path, CATALOGUE_HEADER_BYTE) ? 1 : 0;

    // A copy cut short, as by a write torn off: its first bytes copied aside, and back over it
    char wholePath[DATA_PATH_LENGTH + 8];
    const bool cut = data_copy_path(0, FILE_NAME_SOLAR_CATALOGUE, path, sizeof(path)) &&
                     snprintf(wholePath, sizeof(wholePath), "%s.cut", path) > 0 && copy_file(path, wholePath) &&
                     copy_file(wholePath, path, SolarCatalogHeader::bufferLength + 2 * SolarCatalogBody::bufferLength);
    unlink(wholePath);
    damaged += cut ? 1 : 0;

    // A record of the flash set, whose span differs from the card's: repaired by rebasing
    damaged += data_copy_path(flash, FILE_NAME_SOLAR_EPHEMERIS, path, sizeof(path)) &&
               damage_byte(path, FLASH_PLANET_BYTE) ? 1 : 0;

    // A record out of order: the moon's day 7 holding the series of day 8, sound, at its own index
    const uint8_t moon = SOLAR_INDEX(SOLAR_MOON);
    const uint32_t outOfOrderPlace = (uint32_t) moon * REPAIR_SD_DAYS + 7;
    uint32_t landed = 0;
    const bool headerRead = data_copy_path(2, FILE_NAME_SOLAR_EPHEMERIS, path, sizeof(path)) &&
                            read_test_planets_header(path);
    const bool outOfOrder = headerRead && move_record(path, outOfOrderPlace + 1, moon, 7, &landed) &&
                            landed == outOfOrderPlace;
    damaged += outOfOrder ? 1 : 0;

    // A header copy of the flash set
    const bool headerCopyDamaged = data_header_copies(flash) > 0 &&
                                   data_header_copy_path(flash, 0, FILE_NAME_STAR_POSITIONS, path, sizeof(path)) &&
                                   damage_byte(path, CATALOGUE_HEADER_BYTE);
    *headerCopiesDamaged = headerCopyDamaged ? 1 : 0;

    return damaged;
}

// Whether copy of file holds the same bytes as copy other
static bool copies_same(const char *file, const uint8_t copy, const uint8_t other) {
    char path[DATA_PATH_LENGTH];
    char otherPath[DATA_PATH_LENGTH];

    return data_copy_path(copy, file, path, sizeof(path)) && data_copy_path(other, file, otherPath, sizeof(otherPath))
           && files_same(path, otherPath);
}

static void wrap_test_file_repair(self_test_t *test) {
    char path[DATA_PATH_LENGTH];
    const uint8_t flash = DATA_SET_SD_COPIES;

    const file_check_counts_t made = check_data_files();
    check_true(test, "the repair test's copies made: every copy and header copy whole", made.copiesBad == 0);

    test_note(test, "the repair test's copies in %s, damaged on purpose: the ER lines up to File repair done are "
              "expected", SELF_TEST_FOLDER);

    uint32_t headerCopiesDamaged = 0;
    const uint32_t damaged = damage_repair_copies(&headerCopiesDamaged);
    check_near(test, "copies damaged: a record, a copy missing, a header, a copy cut short, a flash record, a record "
               "out of order", damaged, 6, 0, " copies");

    const file_check_counts_t found = check_data_files();
    check_near(test, "the file check finds every damaged copy and header copy", found.copiesBad,
               damaged + headerCopiesDamaged, 0, " copies");
    check_true(test, "the damaged copies marked", copies_damaged());

    const file_repair_counts_t repaired = repair_files();
    check_near(test, "file repair: every damaged copy repaired", repaired.copiesRepaired, damaged, 0, " copies");
    check_near(test, "file repair: no copy failed", repaired.copiesFailed, 0, 0, " copies");
    check_near(test, "file repair: the damaged header copies written afresh", repaired.headerSetsRepaired,
               headerCopiesDamaged, 0, " sets");
    check_near(test, "file repair: checked again, no copy bad, joins included", repaired.copiesStillBad, 0, 0,
               " copies");
    check_true(test, "file repair: no copy marked damaged any more", !copies_damaged());

    // Byte for byte: the copies of a set are the same, and the flash copy is as made, its records rebased
    check_true(test, "the star catalogue repaired: copy 1 the same as copy 2",
               copies_same(FILE_NAME_STAR_CATALOGUE, 0, 1));
    check_true(test, "the star positions rebuilt: copy 2 the same as copy 1",
               copies_same(FILE_NAME_STAR_POSITIONS, 1, 0));
    check_true(test, "the planet header repaired: copy 2 the same as copy 1",
               copies_same(FILE_NAME_SOLAR_EPHEMERIS, 1, 0));
    check_true(test, "the solar catalogue cut short, rebuilt: copy 1 the same as copy 2",
               copies_same(FILE_NAME_SOLAR_CATALOGUE, 0, 1));
    check_true(test, "the planet record out of order replaced: copy 3 the same as copy 1",
               copies_same(FILE_NAME_SOLAR_EPHEMERIS, 2, 0));

    const bool flashSame = data_copy_path(flash, FILE_NAME_SOLAR_EPHEMERIS, path, sizeof(path)) &&
                           files_same(path, PRISTINE_FLASH_PLANETS);
    check_true(test, "the flash planet record repaired from the card's span, rebased: the copy as made", flashSame);
}

// The flash set's planets given another span, as the navigator chooses one: days RESPAN_FIRST_DAY on of the card's
static constexpr uint16_t RESPAN_FIRST_DAY = 2;
static constexpr uint16_t RESPAN_DAYS = 12;
static const char *RESPAN_EXPECTED = "/sd/navi/test/respan-solar.bin";

/*
 * Rebuilds the flash test copy of the planets with a span of its own, and compares it byte for byte with a file the
 * self test makes of the same days from the card's copy: every record rebased. The header copy follows, the file check
 * finds nothing, and the health counts are as before: a span rebuilt is not damage
 */
static void test_respan(self_test_t *test) {
    char path[DATA_PATH_LENGTH];
    char cardPath[DATA_PATH_LENGTH];
    const uint8_t flash = DATA_SET_SD_COPIES;

    uint32_t cardStart = 0;
    uint32_t cardDays = 0;
    const bool cardSpanned = solarSystemEphemeris.span(0, &cardStart, &cardDays);
    const bool expectedMade = cardSpanned && data_copy_path(0, FILE_NAME_SOLAR_EPHEMERIS, cardPath, sizeof(cardPath))
                              && make_planet_file(cardPath, RESPAN_EXPECTED, RESPAN_FIRST_DAY, RESPAN_DAYS);

    if (!check_true(test, "flash span: the file to compare with made from the card's copy", expectedMade)) {
        return;
    }

    const copy_health_t before = file_copy_health(data_file_slot(FILE_TYPE_SOLAR_EPHEMERIS), flash);
    const bool rebuilt = solarSystemEphemeris.respan(flash, cardStart + RESPAN_FIRST_DAY, RESPAN_DAYS);
    check_true(test, "flash span: the flash copy rebuilt with days of its own, every record sound", rebuilt);

    uint32_t start = 0;
    uint32_t days = 0;
    const bool spanned = solarSystemEphemeris.span(flash, &start, &days);
    check_true(test, "flash span: the flash set's span the one chosen",
               spanned && start == cardStart + RESPAN_FIRST_DAY && days == RESPAN_DAYS);

    const bool same = data_copy_path(flash, FILE_NAME_SOLAR_EPHEMERIS, path, sizeof(path)) &&
                      files_same(path, RESPAN_EXPECTED);
    check_true(test, "flash span: the flash copy the same as made from the card's, every record rebased", same);

    const copy_health_t &after = file_copy_health(data_file_slot(FILE_TYPE_SOLAR_EPHEMERIS), flash);
    check_true(test, "flash span: the health counts of the flash copy as before, nothing marked",
               after.recordsRepaired == before.recordsRepaired && after.repairsFailed == before.repairsFailed &&
               !after.damaged);

    const file_check_counts_t checked = check_data_files();
    check_near(test, "flash span: the file check finds every copy and header copy whole, the header copy the new "
               "span", checked.copiesBad, 0, 0, " copies");

    unlink(RESPAN_EXPECTED);
}

// The masters a flash holds, made again on an empty one
static const char *const FLASH_MASTERS[] = { FILE_NAME_STAR_CATALOGUE, FILE_NAME_STAR_POSITIONS, FILE_NAME_SOLAR_CATALOGUE,
                                             FILE_NAME_SOLAR_EPHEMERIS, FILE_NAME_JUPITER_ECLIPSES,
                                             FILE_NAME_MAGNETIC_MODEL };

// The flash set's test copies taken away, their header copies and folders too, as a new or formatted flash has none
static bool empty_test_flash() {
    char path[DATA_PATH_LENGTH];
    char headerFolder[DATA_PATH_LENGTH] = {};
    const uint8_t flash = DATA_SET_SD_COPIES;
    bool emptied = true;

    for (const char *file : FLASH_MASTERS) {
        emptied = emptied && data_copy_path(flash, file, path, sizeof(path)) && unlink(path) == 0;

        for (uint8_t number = 0; number < data_header_copies(flash); number++) {
            const bool named = data_header_copy_path(flash, number, file, path, sizeof(path));
            emptied = emptied && named && unlink(path) == 0;
            snprintf(headerFolder, sizeof(headerFolder), "%s", path);
            char *slash = strrchr(headerFolder, '/');
            *(slash != nullptr ? slash : headerFolder) = 0;
        }
    }

    const bool copyFolderGone = data_copy_folder(flash, path, sizeof(path)) && rmdir(path) == 0;
    const bool headerFolderGone = headerFolder[0] == 0 || rmdir(headerFolder) == 0;

    if (!emptied || !copyFolderGone || !headerFolderGone) {
        LOG_ERROR("ER1028", "Self test: the flash test copies not all taken away: files %s, %s %s, %s %s",
                  emptied ? "gone" : "not", path, copyFolderGone ? "gone" : "not", headerFolder,
                  headerFolderGone ? "gone" : "not");
    }

    return emptied && copyFolderGone && headerFolderGone;
}

/*
 * An empty flash made again from the card (the user, 2026-12-23): the file check finds every master missing there, and
 * the repair makes each again, its folders too: the catalogues and the stars, the same in both sets, with the card's
 * header (data_header_from_source), the planets over a span of their own (the whole of the test's short card), the
 * eclipses over the planets'
 */
static void test_empty_flash(self_test_t *test) {
    const uint8_t flash = DATA_SET_SD_COPIES;
    const size_t masters = sizeof(FLASH_MASTERS) / sizeof(FLASH_MASTERS[0]);

    if (!check_true(test, "empty flash: the flash test copies, header copies and folders taken away",
                    empty_test_flash())) {
        return;
    }

    const file_check_counts_t found = check_data_files();
    check_near(test, "empty flash: the file check finds every master and header copy missing there", found.copiesBad,
               (double) masters * (1 + data_header_copies(flash)), 0, " copies");

    const file_repair_counts_t repaired = repair_files();
    check_near(test, "empty flash: every master made again", repaired.copiesRepaired, masters, 0, " copies");
    check_near(test, "empty flash: no copy failed", repaired.copiesFailed, 0, 0, " copies");
    // A header copy repaired before its own copy was made fails, though a later one succeeds (seen 2026-12-24)
    check_near(test, "empty flash: no set of header copies failed", repaired.headerSetsFailed, 0, 0, " sets");
    check_true(test, "empty flash: nothing marked any more", !copies_damaged());

    check_true(test, "empty flash: the catalogues and the stars the card's, byte for byte",
               copies_same(FILE_NAME_STAR_CATALOGUE, flash, 0) && copies_same(FILE_NAME_STAR_POSITIONS, flash, 0) &&
               copies_same(FILE_NAME_SOLAR_CATALOGUE, flash, 0));

    uint32_t cardStart = 0;
    uint32_t cardDays = 0;
    uint32_t start = 0;
    uint32_t days = 0;
    uint32_t eclipseStart = 0;
    uint32_t eclipseDays = 0;
    const bool spanned = solarSystemEphemeris.span(0, &cardStart, &cardDays) &&
                         solarSystemEphemeris.span(flash, &start, &days) &&
                         eclipseCalendar.span(flash, &eclipseStart, &eclipseDays);
    check_true(test, "empty flash: the planets over the card's short span, the eclipses over the planets'",
               spanned && start == cardStart && days == cardDays && eclipseStart == start && eclipseDays == days);

    const file_check_counts_t checked = check_data_files();
    check_near(test, "empty flash: the file check finds every copy and header copy whole", checked.copiesBad, 0, 0,
               " copies");
}

void test_file_repair(self_test_t *test) {
    if (!check_true(test, "a copy on the card to repair from, and one in flash",
                    DATA_SET_SD_COPIES >= 2 && DATA_SET_FLASH_COPIES >= 1)) {
        return;
    }

    const bool made = make_repair_copies();

    if (check_true(test, "the repair test's copies made from the navigator's data files", made)) {
        wrap_test_file_repair(test);
        test_respan(test);
        test_eclipse_copies(test);
        test_empty_flash(test);
    }

    use_test_data_copies(false);
}
