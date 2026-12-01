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

// The vertex count check that decides a body index rebuild at startup, reported here as well
static file_check_t check_body_index_vertices(const file_check_t contents, IndexHeader &header) {
    if (contents != FILE_CHECK_OK) {
        return contents;
    }

    LOG_STATUS("Body index: %lu vertices, a complete index has at least %lu", (unsigned long) header.getVertexCount(),
               (unsigned long) BODY_INDEX_MINIMUM_VERTICES);

    if (header.getVertexCount() < BODY_INDEX_MINIMUM_VERTICES) {
        LOG_ERROR("ER0516", "Body index: fewer vertices than a complete index");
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
    results[4] = check_body_index_vertices(check_file("Body index", INDEX_HEAVENLY_BODY, FILE_TYPE_INDEX, false,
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

    struct {
        uint8_t body;
        const char *name;
    } const SOLAR_NAMES[] = {
        { SOLAR_SUN, "Sun" }, { SOLAR_VENUS, "Venus" }, { SOLAR_MOON, "Moon" }, { SOLAR_MARS, "Mars" },
        { SOLAR_JUPITER, "Jupiter" }, { SOLAR_SATURN, "Saturn" },
    };

    for (const auto &solar : SOLAR_NAMES) {
        snprintf(name, sizeof(name), "name of solar system body %u", (unsigned) solar.body);
        check_text(test, name, starNames.getName(solar.body).buffer, solar.name);
    }
}
