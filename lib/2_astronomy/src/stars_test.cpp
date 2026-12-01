#include <stars_types.h>
#include <persistence.h>
#include <ephemeris_files.h>
#include <observation_files.h>
#include <index.h>
#include <body_index.h>
#include <stars_calc.h>
#include "stars_test.h"
#include <Arduino.h>
#include <logging.h>

bool test_almanac(const uint8_t body, Vector3D *direction) {
    almanac_t almanac;
    timepoint_t time;
    time.year = ALMANAC_TEST_YEAR;
    time.month = ALMANAC_TEST_MONTH;
    time.day = ALMANAC_TEST_DAY;
    time.hour = ALMANAC_TEST_HOUR;
    time.minute = 0;
    time.second = 0;

    step0_set_time_body(&almanac, time, body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state == almanac_t::ERROR) {
        LOG_ERROR("ER0530", "Almanac test: body %u could not be computed", (unsigned) body);
        return false;
    }

    if (almanac.state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0531", "Almanac test: body %u stuck in state %d", (unsigned) body, (int) almanac.state);
        return false;
    }

    *direction = almanac.step9.directionIcrs;
    return true;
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
    results[6] = check_file("Observations", ASTRO_OBSERVATIONS, FILE_TYPE_OBSERVATIONS, true,
        observationsHeader, observationRecord,
        [](ObservationsHeader &h) -> uint32_t { return h.getObservationCount(); });
    results[7] = check_file("Intercepts", ASTRO_INTERCEPTS, FILE_TYPE_INTERCEPTS, true,
        interceptsHeader, interceptRecord,
        [](InterceptsHeader &h) -> uint32_t { return h.getInterceptCount(); });
    results[8] = check_file("Fixes", ASTRO_FIXES, FILE_TYPE_FIXES, true,
        fixesHeader, fixRecord,
        [](FixesHeader &h) -> uint32_t { return h.getFixCount(); });

    file_check_counts_t counts;

    for (const file_check_t result : results) {
        counts.ok += result == FILE_CHECK_OK ? 1 : 0;
        counts.absent += result == FILE_CHECK_ABSENT ? 1 : 0;
        counts.bad += result == FILE_CHECK_BAD ? 1 : 0;
    }

    LOG_STATUS("File check done: %d OK, %d absent, %d bad", counts.ok, counts.absent, counts.bad);

    return counts;
}
