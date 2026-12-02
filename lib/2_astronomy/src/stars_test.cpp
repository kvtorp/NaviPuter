#include <stars_types.h>
#include <persistence.h>
#include <ephemeris_files.h>
#include <observation_files.h>
#include <index.h>
#include <body_index.h>
#include <stars_calc.h>
#include "stars_test.h"
#include <self_test.h>
#include <vector.h>
#include <Arduino.h>
#include <logging.h>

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
observation_t testObservation;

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
}


// ************** File diagnostics

typedef enum {
    FILE_CHECK_OK,
    FILE_CHECK_ABSENT,  // Not present, and allowed to be
    FILE_CHECK_BAD
} file_check_t;

// Header, file type and every line of an open file; the file must be closed by the caller
template<typename H, typename R, typename C>
static file_check_t wrap_check_file(const char *label, const uint8_t fileType, H &header, R &record,
                                    C lineCount) {
    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0510", "%s: header could not be read", label);
        return FILE_CHECK_BAD;
    }

    if (header.getFileType() != fileType) {
        LOG_ERROR("ER0511", "%s: file type %u, expected %u", label, (unsigned) header.getFileType(), (unsigned) fileType);
        return FILE_CHECK_BAD;
    }

    const uint32_t lines = lineCount(header);
    const unsigned long start = micros();

    for (uint32_t line = 0; line < lines; line++) {
        record.reset();
        record.readAt(line);

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER0512", "%s: line %lu of %lu could not be read", label, (unsigned long) line, (unsigned long) lines);
            return FILE_CHECK_BAD;
        }
    }

    LOG_STATUS("%s: OK, %lu lines checked in %lu us", label, (unsigned long) lines, micros() - start);
    return FILE_CHECK_OK;
}

// lineCount gives the number of lines from the header
template<typename H, typename R, typename C>
static file_check_t check_file(const char *label, const char *path, const uint8_t fileType, const bool optional,
                               H &header, R &record, C lineCount) {
    const bool present = access(path, F_OK) == 0;

    if (!present && optional) {
        LOG_STATUS("%s: absent", label);
        return FILE_CHECK_ABSENT;
    }

    if (!present) {
        LOG_ERROR("ER0513", "%s: missing, %s", label, path);
        return FILE_CHECK_BAD;
    }

    const int fileDescriptor = open(path, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0514", "%s: could not be opened", label);
        return FILE_CHECK_BAD;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);
    header.reset();
    header.read();

    const file_check_t result = wrap_check_file(label, fileType, header, record, lineCount);

    close(fileDescriptor);
    return result;
}

// The count of matches that decides a body index rebuild at startup, reported here as well: the index must hold one
// name for every body in the catalogues
static file_check_t check_body_index_matches(const file_check_t contents, IndexHeader &header) {
    if (contents != FILE_CHECK_OK) {
        return contents;
    }

    const uint32_t expectedMatches = BodyIndex.countCatalogueBodies();

    LOG_STATUS("Body index: %lu names, the catalogues %lu, in %lu vertices", (unsigned long) header.getMatchCount(),
               (unsigned long) expectedMatches, (unsigned long) header.getVertexCount());

    if (header.getMatchCount() != expectedMatches) {
        LOG_ERROR("ER0534", "Body index: the count of names differs from the catalogues");
        return FILE_CHECK_BAD;
    }

    return FILE_CHECK_OK;
}

// Kept off the stack: an observation line holds a full observation
static StarCatalogueHeader starCatalogueHeader;
static StarCatalogueRecord starCatalogueRecord;
static StarPositionsHeader starPositionsHeader;
static StarPositionsRecord starPositionsRecord(starPositionsHeader);
static PlanetsHeader planetsHeader;
static PlanetsRecord planetsRecord(planetsHeader);
static SolarCatalogHeader solarCatalogHeader;
static SolarCatalogBody solarCatalogBody;
static IndexHeader indexHeader;
static IndexVertex indexVertex;
static PersistenceHeader persistenceHeader;
static PersistenceRecord persistenceRecord;
static ObservationsHeader observationsHeader;
static ObservationRecord observationRecord;
static InterceptsHeader interceptsHeader;
static InterceptRecord interceptRecord;
static FixesHeader fixesHeader;
static FixRecord fixRecord;

// The planet ephemeris holds this many bodies, each for every day of its span
constexpr uint32_t EPHEMERIS_BODIES = 8;

file_check_counts_t check_star_files() {
    LOG_STATUS("File check started");

    file_check_t results[9];

    results[0] = check_file("Star catalogue", ASTRO_STAR_CATALOGUE, FILE_TYPE_STAR_CATALOGUE, false,
        starCatalogueHeader, starCatalogueRecord,
        [](StarCatalogueHeader &h) -> uint32_t { return h.getNumStars(); });
    results[1] = check_file("Star positions", ASTRO_STAR_EPHEMERIS, FILE_TYPE_STAR_POSITIONS, false,
        starPositionsHeader, starPositionsRecord,
        [](StarPositionsHeader &h) -> uint32_t { return (uint32_t) h.getNumStars() * h.getNumYears(); });
    results[2] = check_file("Planet ephemeris", ASTRO_SOLAR_SYSTEM_EPHEMERIS, FILE_TYPE_SOLAR_EPHEMERIS, false,
        planetsHeader, planetsRecord,
        [](PlanetsHeader &h) -> uint32_t { return EPHEMERIS_BODIES * h.getNumDays(); });
    results[3] = check_file("Solar catalogue", ASTRO_SOLAR_SYSTEM_CATALOGUE, FILE_TYPE_SOLAR_CATALOGUE, false,
        solarCatalogHeader, solarCatalogBody,
        [](SolarCatalogHeader &h) -> uint32_t { return h.getNumObjects(); });
    results[4] = check_body_index_matches(check_file("Body index", INDEX_HEAVENLY_BODY, FILE_TYPE_INDEX, false,
        indexHeader, indexVertex,
        [](IndexHeader &h) -> uint32_t { return h.getVertexCount(); }), indexHeader);
    results[5] = check_file("Persistence", PERSISTENCE_FILE, FILE_TYPE_PERSISTENCE, false,
        persistenceHeader, persistenceRecord,
        [](PersistenceHeader &h) -> uint32_t { return 1; });
    results[6] = check_file("Observations", working_path(ASTRO_OBSERVATIONS), FILE_TYPE_OBSERVATIONS, true,
        observationsHeader, observationRecord,
        [](ObservationsHeader &h) -> uint32_t { return h.getObservationCount(); });
    results[7] = check_file("Intercepts", working_path(ASTRO_INTERCEPTS), FILE_TYPE_INTERCEPTS, true,
        interceptsHeader, interceptRecord,
        [](InterceptsHeader &h) -> uint32_t { return h.getInterceptCount(); });
    results[8] = check_file("Fixes", working_path(ASTRO_FIXES), FILE_TYPE_FIXES, true,
        fixesHeader, fixRecord,
        [](FixesHeader &h) -> uint32_t { return h.getFixCount(); });

    file_check_counts_t counts;

    // The working files are the last three
    for (size_t i = 0; i < sizeof(results) / sizeof(results[0]); i++) {
        counts.ok += results[i] == FILE_CHECK_OK ? 1 : 0;
        counts.absent += results[i] == FILE_CHECK_ABSENT ? 1 : 0;
        counts.bad += results[i] == FILE_CHECK_BAD ? 1 : 0;
        counts.workingBad += results[i] == FILE_CHECK_BAD && i >= 6 ? 1 : 0;
    }

    LOG_STATUS("File check done: %d OK, %d absent, %d bad", counts.ok, counts.absent, counts.bad);

    return counts;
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
    const file_check_counts_t counts = check_star_files();

    test_note(test, "%d files OK, %d absent, %d bad; the details are in the STATUS and ER lines above", counts.ok,
              counts.absent, counts.bad);
    check_true(test, "every data file present and whole", counts.bad - counts.workingBad == 0);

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

    const file_check_t contents = check_file("Test body index", TEST_BODY_INDEX, FILE_TYPE_INDEX, false,
        indexHeader, indexVertex, [](IndexHeader &h) -> uint32_t { return h.getVertexCount(); });

    snprintf(name, sizeof(name), "%s: every line of the index sound", how);
    check_true(test, name, contents == FILE_CHECK_OK);

    snprintf(name, sizeof(name), "%s: one name for every body in the catalogues", how);
    check_near(test, name, indexHeader.getMatchCount(), BodyIndex.countCatalogueBodies(), 0, " names");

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
