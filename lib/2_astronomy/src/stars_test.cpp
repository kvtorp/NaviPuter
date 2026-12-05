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

/*
 * Joins: what the file check adds for the data files whose records follow each other in time, to find a record that is
 * sound and at its own index but holds another day or year. The bounds of NaviFication (generation.toml, checks).
 */

// No joins to check: the catalogues and the device's own files
struct NoJoins {
    uint32_t broken = 0;

    template<typename R>
    void check(const char *label, const R &record) { }
};

// Each day of a body's series begins where the day before ends, t = -1 against t = +1, within twice the series'
// accuracy: both ends are on the kernel within it. No body moves less than 5e-4 of its distance in a day
class PlanetJoins {
public:
    uint32_t broken = 0;

    void check(const char *label, const PlanetsRecord &record) {
        double begin[3];
        double end[3];

        for (int axis = 0; axis < 3; axis++) {
            begin[axis] = 0;
            end[axis] = 0;

            for (int order = 0; order <= CHEBYSHEV_DEGREE; order++) {
                const double coefficient = record.getCoefficient(axis, order);
                begin[axis] += order % 2 == 0 ? coefficient : -coefficient;
                end[axis] += coefficient;
            }
        }

        const bool follows = record.getBodyIndex() == previousBody && record.getDayOffset() == previousDay + 1;

        if (follows) {
            const double gap = distance(begin, previousEnd) / length(previousEnd);

            if (gap > 2 * CHECK_SERIES_ACCURACY) {
                LOG_ERROR("ER0536", "%s: body %u, day %u begins %.1e of its distance from where the day before ends, "
                          "more than %.0e", label, (unsigned) record.getBodyIndex(), (unsigned) record.getDayOffset(),
                          gap, 2 * CHECK_SERIES_ACCURACY);
                broken++;
            }
        }

        previousBody = record.getBodyIndex();
        previousDay = record.getDayOffset();
        memcpy(previousEnd, end, sizeof(end));
    }

private:
    int previousBody = -1;
    int previousDay = -1;
    double previousEnd[3] = {};

    static double length(const double *v) {
        return sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    }

    static double distance(const double *a, const double *b) {
        const double d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
        return length(d);
    }
};

// The fourth difference of five years of a star's direction, which cancels its slow curvature and leaves the rounding:
// a year out of place shows in it up to six times over
class StarSmoothness {
public:
    uint32_t broken = 0;

    void check(const char *label, const StarPositionsRecord &record) {
        const bool sameStar = record.getStarIndex() == star;

        star = record.getStarIndex();
        years = sameStar ? years + 1 : 1;

        // The last five years, the newest last
        memmove(directions[0], directions[1], sizeof(directions) - sizeof(directions[0]));
        directions[4][0] = record.getX();
        directions[4][1] = record.getY();
        directions[4][2] = record.getZ();

        if (years < 5) {
            return;
        }

        double fourth[3];

        for (int axis = 0; axis < 3; axis++) {
            fourth[axis] = directions[0][axis] - 4 * directions[1][axis] + 6 * directions[2][axis] -
                           4 * directions[3][axis] + directions[4][axis];
        }

        const double arcseconds = sqrt(fourth[0] * fourth[0] + fourth[1] * fourth[1] + fourth[2] * fourth[2]) *
                                  RAD_TO_DEG * 3600;

        if (arcseconds > CHECK_STAR_SMOOTHNESS) {
            LOG_ERROR("ER0537", "%s: star %u, years %u to %u not smooth, fourth difference %.3f\", more than %.1f\"",
                      label, (unsigned) star, (unsigned) record.getYearIndex() - 4, (unsigned) record.getYearIndex(),
                      arcseconds, CHECK_STAR_SMOOTHNESS);
            broken++;
        }
    }

private:
    int star = -1;
    uint32_t years = 0;
    double directions[5][3] = {};
};

typedef enum {
    FILE_CHECK_OK,
    FILE_CHECK_ABSENT,  // Not present, and allowed to be
    FILE_CHECK_BAD
} file_check_t;

// Header, file type and every line of an open file, its length when recordSize is given, and the joins of the lines;
// the file must be closed by the caller
template<typename H, typename R, typename C, typename J>
static file_check_t wrap_check_file(const char *label, const int fileDescriptor, const uint8_t fileType, H &header,
                                    R &record, C lineCount, const size_t recordSize, J &joins) {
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

    // A data file holds exactly the lines its header says: a short one is torn or has lost a cluster
    const off_t expectedLength = (off_t) (H::bufferLength + (size_t) lines * recordSize);
    const off_t length = recordSize > 0 ? lseek(fileDescriptor, 0, SEEK_END) : expectedLength;

    if (length != expectedLength) {
        LOG_ERROR("ER0535", "%s: %ld bytes, its header says %ld", label, (long) length, (long) expectedLength);
        return FILE_CHECK_BAD;
    }

    for (uint32_t line = 0; line < lines; line++) {
        record.reset();
        record.readAt(line);

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER0512", "%s: line %lu of %lu could not be read", label, (unsigned long) line, (unsigned long) lines);
            return FILE_CHECK_BAD;
        }

        joins.check(label, record);
    }

    if (joins.broken > 0) {
        LOG_ERROR("ER0538", "%s: every line sound, but %lu do not follow the line before", label,
                  (unsigned long) joins.broken);
        return FILE_CHECK_BAD;
    }

    LOG_STATUS("%s: OK, %lu lines checked in %lu us", label, (unsigned long) lines, micros() - start);
    return FILE_CHECK_OK;
}

// lineCount gives the number of lines from the header. recordSize, for a data file, checks its length as well, and
// joins how its lines follow each other
template<typename H, typename R, typename C, typename J>
static file_check_t check_file(const char *label, const char *path, const uint8_t fileType, const bool optional,
                               H &header, R &record, C lineCount, const size_t recordSize, J &joins) {
    const bool present = file_exists(path);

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

    const file_check_t result = wrap_check_file(label, fileDescriptor, fileType, header, record, lineCount, recordSize,
                                                joins);

    close(fileDescriptor);
    return result;
}

template<typename H, typename R, typename C>
static file_check_t check_file(const char *label, const char *path, const uint8_t fileType, const bool optional,
                               H &header, R &record, C lineCount) {
    NoJoins joins;

    return check_file(label, path, fileType, optional, header, record, lineCount, 0, joins);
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

static void tally(file_check_counts_t &counts, const file_check_t result, const bool working) {
    counts.ok += result == FILE_CHECK_OK ? 1 : 0;
    counts.absent += result == FILE_CHECK_ABSENT ? 1 : 0;
    counts.bad += result == FILE_CHECK_BAD ? 1 : 0;
    counts.workingBad += result == FILE_CHECK_BAD && working ? 1 : 0;
}

// Every copy of a data file, each on its own: present, header, file type, length, every line sound at its index, and
// the lines following each other (J, as PlanetJoins)
template<typename J, typename H, typename R, typename C>
static void check_data_file(file_check_counts_t &counts, const char *label, const char *file, const uint8_t fileType,
                            H &header, R &record, C lineCount) {
    char folder[DATA_PATH_LENGTH];
    char path[DATA_PATH_LENGTH];
    char name[DATA_PATH_LENGTH + 32];

    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        const bool pathMade = data_copy_folder(copy, folder, sizeof(folder)) &&
                              data_copy_path(copy, file, path, sizeof(path));
        snprintf(name, sizeof(name), "%s in %s", label, pathMade ? folder : "?");

        J joins;
        const file_check_t result = pathMade
            ? check_file(name, path, fileType, false, header, record, lineCount, R::bufferLength, joins)
            : FILE_CHECK_BAD;

        tally(counts, result, false);
        counts.copiesBad += result == FILE_CHECK_BAD ? 1 : 0;
    }
}

// Whether the first length bytes of two files are the same
static bool same_start(const char *pathA, const char *pathB, const size_t length) {
    uint8_t a[32];
    uint8_t b[32];

    const int descriptorA = open(pathA, O_RDONLY);
    const int descriptorB = open(pathB, O_RDONLY);
    const ssize_t readA = descriptorA >= 0 && length <= sizeof(a) ? read(descriptorA, a, length) : -1;
    const ssize_t readB = descriptorB >= 0 && length <= sizeof(b) ? read(descriptorB, b, length) : -1;

    if (descriptorA >= 0) {
        close(descriptorA);
    }

    if (descriptorB >= 0) {
        close(descriptorB);
    }

    return readA == (ssize_t) length && readB == (ssize_t) length && memcmp(a, b, length) == 0;
}

// One header copy: its header sound, of its file type, nothing after it, and the header of the set's first copy
template<typename H>
static file_check_t wrap_check_header_copy(const char *label, const int fileDescriptor, const uint8_t fileType,
                                           H &header) {
    header.setFileDescriptor(fileDescriptor);
    header.reset();
    header.read();

    if (header.getState() != RecordState::Synced || header.getFileType() != fileType) {
        LOG_ERROR("ER0539", "%s: header not sound, or of another file type", label);
        return FILE_CHECK_BAD;
    }

    const off_t length = lseek(fileDescriptor, 0, SEEK_END);

    if (length != (off_t) H::bufferLength) {
        LOG_ERROR("ER0540", "%s: %ld bytes, a header is %u", label, (long) length, (unsigned) H::bufferLength);
        return FILE_CHECK_BAD;
    }

    return FILE_CHECK_OK;
}

// Every header copy of every set of a data file (data_header_copy_path)
template<typename H>
static void check_header_copies(file_check_counts_t &counts, const char *label, const char *file,
                                const uint8_t fileType, H &header) {
    char path[DATA_PATH_LENGTH];
    char copyPath[DATA_PATH_LENGTH];
    char name[DATA_PATH_LENGTH + 32];

    // The first copy of each set: the card's, then the flash's
    const uint8_t firstCopies[] = { 0, DATA_SET_SD_COPIES };

    for (const uint8_t copy : firstCopies) {
        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            const bool pathMade = data_header_copy_path(copy, number, file, path, sizeof(path)) &&
                                  data_copy_path(copy, file, copyPath, sizeof(copyPath));
            snprintf(name, sizeof(name), "%s header in %s", label, pathMade ? path : "?");

            const int fileDescriptor = pathMade ? open(path, O_RDONLY) : -1;

            if (fileDescriptor < 0) {
                LOG_ERROR("ER0541", "%s: missing", name);
                tally(counts, FILE_CHECK_BAD, false);
                counts.copiesBad++;
                continue;
            }

            const file_check_t checked = wrap_check_header_copy(name, fileDescriptor, fileType, header);
            close(fileDescriptor);

            const bool same = same_start(path, copyPath, H::bufferLength);

            if (checked == FILE_CHECK_OK && !same) {
                LOG_ERROR("ER0542", "%s: not the header of %s", name, copyPath);
            }

            const file_check_t result = checked == FILE_CHECK_OK && same ? FILE_CHECK_OK : FILE_CHECK_BAD;

            if (result == FILE_CHECK_OK) {
                LOG_STATUS("%s: OK, the header of %s", name, copyPath);
            }

            tally(counts, result, false);
            counts.copiesBad += result == FILE_CHECK_BAD ? 1 : 0;
        }
    }
}

file_check_counts_t check_star_files() {
    LOG_STATUS("File check started");

    file_check_counts_t counts;

    check_data_file<NoJoins>(counts, "Star catalogue", FILE_NAME_STAR_CATALOGUE, FILE_TYPE_STAR_CATALOGUE,
        starCatalogueHeader, starCatalogueRecord, star_catalogue_records);
    check_data_file<StarSmoothness>(counts, "Star positions", FILE_NAME_STAR_POSITIONS, FILE_TYPE_STAR_POSITIONS,
        starPositionsHeader, starPositionsRecord, star_positions_records);
    check_data_file<PlanetJoins>(counts, "Planet ephemeris", FILE_NAME_SOLAR_EPHEMERIS, FILE_TYPE_SOLAR_EPHEMERIS,
        planetsHeader, planetsRecord, planets_records);
    check_data_file<NoJoins>(counts, "Solar catalogue", FILE_NAME_SOLAR_CATALOGUE, FILE_TYPE_SOLAR_CATALOGUE,
        solarCatalogHeader, solarCatalogBody, solar_catalogue_records);

    check_header_copies(counts, "Star catalogue", FILE_NAME_STAR_CATALOGUE, FILE_TYPE_STAR_CATALOGUE,
        starCatalogueHeader);
    check_header_copies(counts, "Star positions", FILE_NAME_STAR_POSITIONS, FILE_TYPE_STAR_POSITIONS,
        starPositionsHeader);
    check_header_copies(counts, "Planet ephemeris", FILE_NAME_SOLAR_EPHEMERIS, FILE_TYPE_SOLAR_EPHEMERIS,
        planetsHeader);
    check_header_copies(counts, "Solar catalogue", FILE_NAME_SOLAR_CATALOGUE, FILE_TYPE_SOLAR_CATALOGUE,
        solarCatalogHeader);

    tally(counts, check_body_index_matches(check_file("Body index", INDEX_HEAVENLY_BODY, FILE_TYPE_INDEX, false,
        indexHeader, indexVertex,
        [](IndexHeader &h) -> uint32_t { return h.getVertexCount(); }), indexHeader), false);
    tally(counts, check_file("Persistence", PERSISTENCE_FILE, FILE_TYPE_PERSISTENCE, false,
        persistenceHeader, persistenceRecord,
        [](PersistenceHeader &h) -> uint32_t { return 1; }), false);
    tally(counts, check_file("Observations", working_path(ASTRO_OBSERVATIONS), FILE_TYPE_OBSERVATIONS, true,
        observationsHeader, observationRecord,
        [](ObservationsHeader &h) -> uint32_t { return h.getObservationCount(); }), true);
    tally(counts, check_file("Intercepts", working_path(ASTRO_INTERCEPTS), FILE_TYPE_INTERCEPTS, true,
        interceptsHeader, interceptRecord,
        [](InterceptsHeader &h) -> uint32_t { return h.getInterceptCount(); }), true);
    tally(counts, check_file("Fixes", working_path(ASTRO_FIXES), FILE_TYPE_FIXES, true,
        fixesHeader, fixRecord,
        [](FixesHeader &h) -> uint32_t { return h.getFixCount(); }), true);

    LOG_STATUS("File check done: %d OK, %d absent, %d bad, of them %d copies of the data files", counts.ok,
               counts.absent, counts.bad, counts.copiesBad);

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

// The star catalogue into every copy of the self test's, and its header into every header copy
static bool make_test_copies(const char *source) {
    char path[DATA_PATH_LENGTH];

    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        const bool pathMade = data_copy_path(copy, FILE_NAME_STAR_CATALOGUE, path, sizeof(path));
        const bool copied = pathMade && copy_file(source, path);

        if (!copied) {
            return false;
        }

        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            const bool headerPathMade = data_header_copy_path(copy, number, FILE_NAME_STAR_CATALOGUE, path,
                                                              sizeof(path));
            const bool headerCopied = headerPathMade && copy_file(source, path, StarCatalogueHeader::bufferLength);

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

    const bool made = make_test_copies(source);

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
 * Every record of the first TEST_DAYS days, read from the source and saved into the test file. A record is read under
 * the source's header, which the header record is set to, and saved under the test file's: the same record, rebased,
 * by its key fields, as file hardening will repair a copy from another
 */
static bool wrap_make_test_planets(const int from, const int to) {
    PlanetsHeader source;
    source.setFileDescriptor(from);
    source.reset();
    source.read();

    if (source.getState() != RecordState::Synced || source.getNumDays() < TEST_DAYS) {
        LOG_ERROR("ER1016", "Self test: the planet file to make the test file from has no sound header of %u days",
                  (unsigned) TEST_DAYS);
        return false;
    }

    for (uint8_t body = 0; body < EPHEMERIS_BODIES; body++) {
        for (uint16_t day = 0; day < TEST_DAYS; day++) {
            const bool sourceSet = testPlanetsHeader.make(source.getJulianStart(), source.getNumDays());

            testPlanetsRecord.setFileDescriptor(from);
            testPlanetsRecord.reset();
            testPlanetsRecord.readAt((uint32_t) body * source.getNumDays() + day);

            const bool read = testPlanetsRecord.getState() == RecordState::Synced;
            const bool testSet = testPlanetsHeader.make(source.getJulianStart(), TEST_DAYS);

            if (!sourceSet || !read || !testSet) {
                LOG_ERROR("ER1017", "Self test: body %u, day %u could not be read for the test planet file",
                          (unsigned) body, (unsigned) day);
                return false;
            }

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

static bool make_test_planets(const char *source) {
    const int from = open(source, O_RDONLY);

    if (from < 0) {
        LOG_ERROR("ER1019", "Self test: %s could not be opened to make the test planet file", source);
        return false;
    }

    const int to = open(TEST_PLANETS, O_RDWR | O_CREAT | O_TRUNC);

    if (to < 0) {
        close(from);
        LOG_ERROR("ER1020", "Self test: %s could not be made", TEST_PLANETS);
        return false;
    }

    const bool made = wrap_make_test_planets(from, to);
    close(to);
    close(from);

    return made;
}

/*
 * Reads the record at index from the test file and saves it with other key fields, so that it lands where they put
 * it. False if that could not be done. The test header must hold the test file's header
 */
static bool move_test_record(const uint32_t index, const uint8_t body, const uint16_t day, uint32_t *landed) {
    const int fileDescriptor = open(TEST_PLANETS, O_RDWR);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER1021", "Self test: %s could not be opened to move a record", TEST_PLANETS);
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

static file_check_t check_test_planets(PlanetJoins &joins) {
    PlanetsHeader header;
    PlanetsRecord record(header);

    return check_file("Test planet file", TEST_PLANETS, FILE_TYPE_SOLAR_EPHEMERIS, false, header, record,
                      planets_records, PlanetsRecord::bufferLength, joins);
}

static void wrap_test_misplaced_records(self_test_t *test, const char *source) {
    char name[128];
    const uint32_t movedPlace = (uint32_t) MOVED_BODY * TEST_DAYS + MOVED_DAY;

    const bool made = make_test_planets(source);

    if (!check_true(test, "a test planet file made, every record rebased into it", made)) {
        return;
    }

    PlanetJoins madeJoins;
    check_true(test, "the test planet file: every line sound, and every day beginning where the day before ends",
               check_test_planets(madeJoins) == FILE_CHECK_OK);

    test_note(test, "records moved on purpose in %s: the ER0103, ER0536 and ER0538 lines are expected", TEST_PLANETS);

    // A day of another day: the series of the next day, with the key fields of this one. Sound, at its own index
    uint32_t landed = 0;
    const bool dayMoved = move_test_record(movedPlace + 1, MOVED_BODY, MOVED_DAY, &landed);
    snprintf(name, sizeof(name), "body %u, day %u holding the series of day %u", (unsigned) MOVED_BODY,
             (unsigned) MOVED_DAY, (unsigned) MOVED_DAY + 1);

    if (check_true(test, name, dayMoved && landed == movedPlace)) {
        PlanetJoins joins;
        const file_check_t result = check_test_planets(joins);

        check_true(test, "a day of another day: read sound, at its own index", test_record_sound(movedPlace));
        check_true(test, "a day of another day: found by the joins", result == FILE_CHECK_BAD && joins.broken > 0);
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
