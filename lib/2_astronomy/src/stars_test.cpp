//
// Created by kvtor on 25/09/2026.
//
#include <stars_types.h>
#include <persistence.h>
#include <ephemeris_files.h>
#include <observation_files.h>
#include <index.h>
#include <body_index.h>
#include <stars_calc.h>
#include "stars_test.h"
#include <Arduino.h>
#include <vector.h>
#include <angles.h>
#include <logging.h>

void serial_dump_observation(const almanac_t &observation) {

    Serial.println("Step 0");
    Serial.println("JD of observation");
    Serial.println(observation.step0.timepoint.julianDate, 6);
    Serial.println(observation.step0.timepoint.julianDay);
    Serial.println(observation.step0.timepoint.julianDateFraction, 8);
    Serial.println("Earth attitude");
    Serial.print("x ( ");
    Serial.print(observation.step0.equinoxXAxis.x, 6);
    Serial.print(", ");
    Serial.print(observation.step0.equinoxXAxis.y, 6);
    Serial.print(", ");
    Serial.print(observation.step0.equinoxXAxis.z, 6);
    Serial.println(")");
    Serial.println();
    Serial.print("y ( ");
    Serial.print(observation.step0.equatorYAxis.x, 6);
    Serial.print(", ");
    Serial.print(observation.step0.equatorYAxis.y, 6);
    Serial.print(", ");
    Serial.print(observation.step0.equatorYAxis.z, 6);
    Serial.println(")");
    Serial.println();
    Serial.print("z ( ");
    Serial.print(observation.step0.celestialPoleZAxis.x, 6);
    Serial.print(", ");
    Serial.print(observation.step0.celestialPoleZAxis.y, 6);
    Serial.print(", ");
    Serial.print(observation.step0.celestialPoleZAxis.z, 6);
    Serial.println(")");

    Serial.print("|x| = ");
    Serial.println(norm(observation.step0.equinoxXAxis), 8);
    Serial.print("|y| = ");
    Serial.println(norm(observation.step0.equatorYAxis), 8);
    Serial.print("|z| = ");
    Serial.println(norm(observation.step0.celestialPoleZAxis), 8);

    Vector3D v = cross(observation.step0.equinoxXAxis, observation.step0.equatorYAxis);
    Serial.print("x cross y = ( ");
    Serial.print(v.x, 6);
    Serial.print(", ");
    Serial.print(v.y, 6);
    Serial.print(", ");
    Serial.print(v.z, 6);
    Serial.println(")");
    Serial.print("|x cross y| = ");
    Serial.println(norm(v));
    Serial.print("|x cross y - z| = ");
    v = v - observation.step0.celestialPoleZAxis;
    Serial.println(norm(v), 8);


    Serial.println();


    Serial.println("Step 1");
    Serial.println("Earth position");
    Serial.print("x ");
    Serial.print(observation.step1.earthPosition.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step1.earthPosition.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step1.earthPosition.z, 6);
    Serial.println();
    Serial.println();
    Serial.println("Step 2");
    Serial.println("Position at observation");
    Serial.print("x ");
    Serial.print(observation.step2.preLightPosition.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step2.preLightPosition.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step2.preLightPosition.z, 6);
    Serial.println();
    Serial.println("Naive distance");
    Serial.println(observation.step2.distance);
    Serial.println();
    Serial.println("Step 3");
    Serial.println("Light hesitation");
    Serial.print((observation.step0.timepoint.julianDate - observation.step3.timepoint.julianDate) * 24 * 60, 2);
    Serial.println(" min");
    Serial.println();
    Serial.println("Step 5");
    Serial.println("Light speed compensated position");
    Serial.print("x ");
    Serial.print(observation.step5.position.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step5.position.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step5.position.z, 6);
    Serial.println();
    Serial.println("Step 8");
    Serial.println("Direction from observer");
    Serial.print("x ");
    Serial.print(observation.step8.direction.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step8.direction.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step8.direction.z, 6);
    Serial.println();
    Serial.println(observation.step8.distance, 6);
    Serial.println();
    Serial.println("Step 9");
    Serial.println("Aberrated direction");
    Serial.print("x ");
    Serial.print(observation.step9.directionIcrs.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step9.directionIcrs.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step9.directionIcrs.z, 6);
    Serial.println();

    double latitude = rad2deg(asin(observation.step9.directionIcrs.z));
    double longitude = rad2deg(atan2(observation.step9.directionIcrs.y, observation.step9.directionIcrs.x));
    int degrees, hours, minutes;
    double seconds;

    longitude = longitude / 15;
    hours = int(longitude);
    longitude = longitude - hours;
    longitude = longitude * 60;
    if (longitude < 0)
        longitude+= 360;

    minutes = int(longitude);
    longitude = longitude - minutes;
    seconds = longitude * 60;

    Serial.print(hours);
    Serial.print(" h ");
    Serial.print(minutes);
    Serial.print(" m ");
    Serial.println(seconds);

    degrees = int(latitude);
    latitude = abs(latitude) - abs(degrees);
    latitude = latitude * 60;
    minutes = int(latitude);
    latitude = latitude - minutes;
    seconds = latitude * 60;

    Serial.print(degrees);
    Serial.print(" d ");
    Serial.print(minutes);
    Serial.print(" m ");
    Serial.println(seconds);

    Serial.println("Step 10");
    Serial.println("Precessed and Nutated direction");
    latitude = rad2deg(asin(observation.step10.directionOfDate.z));
    longitude = rad2deg(atan2(observation.step10.directionOfDate.y, observation.step10.directionOfDate.x));

    if (longitude < 0)
        longitude+= 360;

    longitude = longitude / 15;
    hours = int(longitude);
    longitude = longitude - hours;
    longitude = longitude * 60;
    minutes = int(longitude);
    longitude = longitude - minutes;
    seconds = longitude * 60;

    Serial.print(hours);
    Serial.print(" h ");
    Serial.print(minutes);
    Serial.print(" m ");
    Serial.println(seconds);

    degrees = int(latitude);
    latitude = abs(latitude) - abs(degrees);
    latitude = latitude * 60;
    minutes = int(latitude);
    latitude = latitude - minutes;
    seconds = latitude * 60;

    Serial.print(degrees);
    Serial.print(" d ");
    Serial.print(minutes);
    Serial.print(" m ");
    Serial.println(seconds);

    Serial.println("Step 11");
    Serial.println("Geographic position, geocentric latitude and east longitude, degrees");
    Serial.println(rad2deg(asin(observation.step11.groundLocation.z)), 6);
    Serial.println(rad2deg(atan2(observation.step11.groundLocation.y, observation.step11.groundLocation.x)), 6);
}


void AlmanacTest::display() {
    keys.setListener(this);
    screen.clearScreen();
//    screen.canvas->println("Almanac test");
//    screen.update();

    compute_body(SOLAR_VENUS);
    compute_body(SOLAR_MARS);
    compute_body(SOLAR_JUPITER);
    compute_body(SOLAR_MOON);

    screen.update();
}

void AlmanacTest::compute_body(const uint8_t body) {
    almanac_t observation;
    timepoint_t t;
    t.year = 2026;
    t.month = 9;
    t.day = 13;
    t.hour = 22;
    t.minute = 0;
    t.second = 0;

    step0_set_time_body(&observation, t, body, { .x = 0, .y = 0, .z = 0 });

    unsigned long tst = micros();

    for (int i = 0; i < calculate_sky_position.length; i++) {
        calculate_sky_position.bullets[i](&observation);
        if (observation.state == observation.ERROR) {
            screen.canvas->println("Error calculating position");
            return;
        }
    }

    if (observation.state != observation.COMPLETE) {
        screen.canvas->println("State machine stuck");
        return;
    }

    // rad2deg() multiplies by 57.295779513082320876798154814105
    double latitude = rad2deg(asin(observation.step9.directionIcrs.z));
    double longitude = rad2deg(atan2(observation.step9.directionIcrs.y, observation.step9.directionIcrs.x));

    if (longitude < 0) {
        longitude+= 360;
    }

    int degrees, hours, minutes;
    double seconds;

    longitude = longitude / 15;
    hours = int(longitude);
    longitude = longitude - hours;
    longitude = longitude * 60;
    minutes = int(longitude);
    longitude = longitude - minutes;
    seconds = longitude * 60;

    screen.canvas->print(hours);
    screen.canvas->print("h ");
    screen.canvas->print(minutes);
    screen.canvas->print(" ");
    screen.canvas->println(seconds);

    degrees = int(latitude);
    latitude = abs(latitude) - abs(degrees);
    latitude = latitude * 60;
    minutes = int(latitude);
    latitude = latitude - minutes;
    seconds = latitude * 60;

    screen.canvas->print(degrees);
    screen.canvas->print("d ");
    screen.canvas->print(minutes);
    screen.canvas->print(" ");
    screen.canvas->println(seconds);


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

void CheckStarFiles::display() {
    keys.setListener(this);
    screen.clearScreen();
    screen.canvas->println("Checking files...");
    screen.update();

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

    int counts[3] = {};

    for (const file_check_t result : results) {
        counts[result]++;
    }

    LOG_STATUS("File check done: %d OK, %d absent, %d bad", counts[FILE_CHECK_OK], counts[FILE_CHECK_ABSENT],
               counts[FILE_CHECK_BAD]);

    screen.clearScreen();
    screen.canvas->println("File check");
    screen.canvas->printf("%d OK\n", counts[FILE_CHECK_OK]);
    screen.canvas->printf("%d absent\n", counts[FILE_CHECK_ABSENT]);
    screen.canvas->printf("%d bad\n", counts[FILE_CHECK_BAD]);
    screen.canvas->println("Details on Serial");
    screen.update();
}
