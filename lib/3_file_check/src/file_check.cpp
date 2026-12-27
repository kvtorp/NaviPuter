#include "file_check.h"
#include <file_formats.h>
#include <data_files.h>
#include <persistence.h>
#include <ephemeris_files.h>
#include <eclipse_calendar.h>
#include <observation_files.h>
#include <index.h>
#include <body_index.h>
#include <stars_types.h>
#include <Arduino.h>
#include <logging.h>
#include <system_store.h>
#include <collections.h>
#include <fcntl.h>
#include <device_clock.h>
#include <stars_calc.h>
#include <magnetic_model.h>

// What the last check found that the copies do not cover: the body index, rebuilt by repair, and the navigator's own
// files, which have no copies yet
static bool bodyIndexDamaged = false;
static int userFilesDamaged = 0;

// The data file and copy being read through, for its progress; nullptr for a file read too quickly to tell
static const char *progressLabel = nullptr;
static uint8_t progressCopy = 0;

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

// Each eclipse after the one before, of a moon of Jupiter's, its maps differing in that moon
class EclipseOrder {
public:
    uint32_t broken = 0;

    void check(const char *label, const EclipseRecord &record) {
        const double date = record.getJulianDate();
        const bool follows = date > previousDate && eclipse_record_possible(record);

        if (!follows) {
            LOG_ERROR("ER0553", "%s: eclipse %u, event %u at %.5f, after one at %.5f: out of order, or not possible",
                      label, (unsigned) record.getOrder(), (unsigned) record.getEvent(), date, previousDate);
            broken++;
        }

        previousDate = date;
    }

private:
    double previousDate = 0;
};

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
        if (progressLabel != nullptr) {
            file_progress(progressLabel, progressCopy, line, lines);
        }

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

static file_check_reporter_t reporter = nullptr;

void set_file_check_reporter(const file_check_reporter_t given) {
    reporter = given;
}

static file_check_starting_t starting = nullptr;

void set_file_check_starting(const file_check_starting_t given) {
    starting = given;
}

static void begun(const char *label, const char *path) {
    if (starting != nullptr) {
        starting(label, path);
    }
}

static file_check_t reported(const char *label, const char *path, const file_check_t verdict) {
    if (reporter != nullptr) {
        reporter(label, path, verdict);
    }

    return verdict;
}

// lineCount gives the number of lines from the header. recordSize, for a data file, checks its length as well, and
// joins how its lines follow each other
template<typename H, typename R, typename C, typename J>
static file_check_t check_file(const char *label, const char *path, const uint8_t fileType, const bool optional,
                               H &header, R &record, C lineCount, const size_t recordSize, J &joins) {
    begun(label, path);
    const bool present = file_exists(path);

    if (!present && optional) {
        LOG_STATUS("%s: absent", label);
        return reported(label, path, FILE_CHECK_ABSENT);
    }

    if (!present) {
        LOG_ERROR("ER0513", "%s: missing, %s", label, path);
        return reported(label, path, FILE_CHECK_BAD);
    }

    const int fileDescriptor = open_file(path, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0514", "%s: could not be opened", label);
        return reported(label, path, FILE_CHECK_BAD);
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);
    header.reset();
    header.read();

    const file_check_t result = wrap_check_file(label, fileDescriptor, fileType, header, record, lineCount, recordSize,
                                                joins);

    close(fileDescriptor);
    return reported(label, path, result);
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
static EclipsesHeader eclipsesHeader;
static EclipseRecord eclipseRecord;
static MagneticModelHeader magneticHeader;
static MagneticCoefficient magneticCoefficient;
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

    for (uint8_t copy = 0; copy < data_file_copies(fileType); copy++) {
        // In flash-only mode the card's copies are not checked: they are not there
        if (!data_copy_reachable(copy)) {
            continue;
        }

        const bool pathMade = data_copy_folder(copy, folder, sizeof(folder)) &&
                              data_copy_path(copy, file, path, sizeof(path));
        snprintf(name, sizeof(name), "%s in %s", label, pathMade ? folder : "?");

        J joins;
        progressLabel = label;
        progressCopy = copy;
        const file_check_t result = pathMade
            ? check_file(name, path, fileType, false, header, record, lineCount, R::bufferLength, joins)
            : FILE_CHECK_BAD;
        progressLabel = nullptr;

        tally(counts, result, false);
        counts.copiesBad += result == FILE_CHECK_BAD ? 1 : 0;

        copy_health_t &health = file_copy_health(data_file_slot_named(fileType, file), copy);
        health.damaged = health.damaged || result == FILE_CHECK_BAD;
        health.outOfOrder = health.outOfOrder || joins.broken > 0;
        health.lastCheckBoot = boot_number();
        health.lastCheckSound = result == FILE_CHECK_OK;
    }
}

// Whether the first length bytes of two files are the same: up to 64, the longest header
static bool same_start(const char *pathA, const char *pathB, const size_t length) {
    uint8_t a[64];
    uint8_t b[64];

    const int descriptorA = open_file(pathA, O_RDONLY);
    const int descriptorB = open_file(pathB, O_RDONLY);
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

    // The first copy of each set: the card's, then the flash's, where the file is carried
    const uint8_t firstCopies[] = { 0, DATA_SET_SD_COPIES };

    for (const uint8_t copy : firstCopies) {
        const bool carried = copy < data_file_copies(fileType);

        for (uint8_t number = 0; carried && number < data_header_copies(copy) && data_copy_reachable(copy); number++) {
            const bool pathMade = data_header_copy_path(copy, number, file, path, sizeof(path)) &&
                                  data_copy_path(copy, file, copyPath, sizeof(copyPath));
            snprintf(name, sizeof(name), "%s header in %s", label, pathMade ? path : "?");
            begun(name, path);

            const int fileDescriptor = pathMade ? open_file(path, O_RDONLY) : -1;

            copy_health_t &health = file_copy_health(data_file_slot_named(fileType, file), copy);

            if (fileDescriptor < 0) {
                LOG_ERROR("ER0541", "%s: missing", name);
                reported(name, path, FILE_CHECK_BAD);
                tally(counts, FILE_CHECK_BAD, false);
                counts.copiesBad++;
                health.headerCopyDamaged[number] = true;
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

            reported(name, path, result);
            tally(counts, result, false);
            counts.copiesBad += result == FILE_CHECK_BAD ? 1 : 0;
            health.headerCopyDamaged[number] = health.headerCopyDamaged[number] || result == FILE_CHECK_BAD;
        }
    }
}

file_check_counts_t check_data_files() {
    file_check_counts_t counts;

    check_data_file<NoJoins>(counts, "Star catalogue", FILE_NAME_STAR_CATALOGUE, FILE_TYPE_STAR_CATALOGUE,
        starCatalogueHeader, starCatalogueRecord, star_catalogue_records);
    check_data_file<StarSmoothness>(counts, "Star positions", FILE_NAME_STAR_POSITIONS, FILE_TYPE_STAR_POSITIONS,
        starPositionsHeader, starPositionsRecord, star_positions_records);
    check_data_file<PlanetJoins>(counts, "Planet ephemeris", FILE_NAME_SOLAR_EPHEMERIS, FILE_TYPE_SOLAR_EPHEMERIS,
        planetsHeader, planetsRecord, planets_records);
    check_data_file<NoJoins>(counts, "Solar catalogue", FILE_NAME_SOLAR_CATALOGUE, FILE_TYPE_SOLAR_CATALOGUE,
        solarCatalogHeader, solarCatalogBody, solar_catalogue_records);
    check_data_file<EclipseOrder>(counts, "Eclipses", FILE_NAME_JUPITER_ECLIPSES, FILE_TYPE_JUPITER_ECLIPSES,
        eclipsesHeader, eclipseRecord, eclipses_records);
    check_data_file<NoJoins>(counts, "Magnetic model", FILE_NAME_MAGNETIC_MODEL, FILE_TYPE_MAGNETIC_MODEL,
        magneticHeader, magneticCoefficient, magnetic_model_records);

    check_header_copies(counts, "Star catalogue", FILE_NAME_STAR_CATALOGUE, FILE_TYPE_STAR_CATALOGUE,
        starCatalogueHeader);
    check_header_copies(counts, "Star positions", FILE_NAME_STAR_POSITIONS, FILE_TYPE_STAR_POSITIONS,
        starPositionsHeader);
    check_header_copies(counts, "Planet ephemeris", FILE_NAME_SOLAR_EPHEMERIS, FILE_TYPE_SOLAR_EPHEMERIS,
        planetsHeader);
    check_header_copies(counts, "Solar catalogue", FILE_NAME_SOLAR_CATALOGUE, FILE_TYPE_SOLAR_CATALOGUE,
        solarCatalogHeader);
    check_header_copies(counts, "Eclipses", FILE_NAME_JUPITER_ECLIPSES, FILE_TYPE_JUPITER_ECLIPSES, eclipsesHeader);
    static_assert(MagneticModelHeader::bufferLength <= 64, "same_start compares a header of up to 64 bytes");
    check_header_copies(counts, "Magnetic model", FILE_NAME_MAGNETIC_MODEL, FILE_TYPE_MAGNETIC_MODEL, magneticHeader);

    // A newer model in a sound copy takes the place of the older in the others (info/magnetic.md): they are removed,
    // and counted bad, for the repair to make again
    counts.copiesBad += magneticModel.supersede();

    return counts;
}

file_check_counts_t check_background_files() {
    file_check_counts_t counts;
    LOG_STATUS("Background check started");

    // Background information, on the card's copies alone (info/lights.md); the self test's own copies hold the masters
    // only, made from the navigator's for its tests of the copies
    if (data_copies_testing()) {
        return counts;
    }

    // On the stack, as they are used here alone: no RAM taken from the indexes built in memory
    CollectionHeader collectionHeader;
    CollectionRecord collectionRecord;
    CollectionIndexHeader collectionIndexHeader;
    CollectionIndexRecord collectionIndexRecord;
    LocationIndexHeader locationIndexHeader;
    LocationIndexRecord locationIndexRecord;
    LocationListsHeader locationListsHeader;
    LocationListsRecord locationListsRecord;
    char label[32];

    for (const collection_files_t &files : COLLECTIONS) {
        snprintf(label, sizeof(label), "%s places", files.label);
        check_data_file<NoJoins>(counts, label, files.places, FILE_TYPE_BACKGROUND_WAYPOINTS,
            collectionHeader, collectionRecord,
            [](CollectionHeader &h) -> uint32_t { return h.getNumSlots(); });
        check_header_copies(counts, label, files.places, FILE_TYPE_BACKGROUND_WAYPOINTS, collectionHeader);

        // A collection seen near alone has no name index
        if (files.index != nullptr) {
            snprintf(label, sizeof(label), "%s index", files.label);
            check_data_file<NoJoins>(counts, label, files.index, FILE_TYPE_BACKGROUND_INDEX,
                collectionIndexHeader, collectionIndexRecord,
                [](CollectionIndexHeader &h) -> uint32_t { return h.getVertexCount(); });
            check_header_copies(counts, label, files.index, FILE_TYPE_BACKGROUND_INDEX, collectionIndexHeader);
        }

        snprintf(label, sizeof(label), "%s locations", files.label);
        check_data_file<NoJoins>(counts, label, files.locationIndex, FILE_TYPE_BACKGROUND_LOCATION_INDEX,
            locationIndexHeader, locationIndexRecord,
            [](LocationIndexHeader &h) -> uint32_t { return h.getVertexCount(); });
        check_header_copies(counts, label, files.locationIndex, FILE_TYPE_BACKGROUND_LOCATION_INDEX,
            locationIndexHeader);

        snprintf(label, sizeof(label), "%s lists", files.label);
        check_data_file<NoJoins>(counts, label, files.locationLists, FILE_TYPE_BACKGROUND_LOCATION_LISTS,
            locationListsHeader, locationListsRecord,
            [](LocationListsHeader &h) -> uint32_t { return h.getEntryCount(); });
        check_header_copies(counts, label, files.locationLists, FILE_TYPE_BACKGROUND_LOCATION_LISTS,
            locationListsHeader);
    }

    LOG_STATUS("Background check done: %d OK, %d absent, %d bad", counts.ok, counts.absent, counts.bad);

    return counts;
}

file_check_counts_t check_files() {
    LOG_STATUS("File check started");

    file_check_counts_t counts = check_data_files();
    const int badBefore = counts.bad;

    tally(counts, check_body_index_matches(check_file("Body index", body_index_path(), FILE_TYPE_INDEX, false,
        indexHeader, indexVertex,
        [](IndexHeader &h) -> uint32_t { return h.getVertexCount(); }), indexHeader), false);
    counts.bodyIndexBad = counts.bad - badBefore;
    bodyIndexDamaged = counts.bodyIndexBad > 0;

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

    counts.userBad = counts.bad - counts.copiesBad - counts.bodyIndexBad;
    userFilesDamaged = counts.userBad;
    counts.ownCopiesBad = check_own_copies();

    LOG_STATUS("File check done: %d OK, %d absent, %d bad, of them %d copies of the data files; %d copies of own files "
               "not sound", counts.ok, counts.absent, counts.bad, counts.copiesBad, counts.ownCopiesBad);

    return counts;
}



file_check_t check_planet_file(const char *label, const char *path, uint32_t *joinsBroken) {
    PlanetsHeader header;
    PlanetsRecord record(header);
    PlanetJoins joins;

    const file_check_t result = check_file(label, path, FILE_TYPE_SOLAR_EPHEMERIS, false, header, record,
                                           planets_records, PlanetsRecord::bufferLength, joins);
    *joinsBroken = joins.broken;

    return result;
}

file_check_t check_index_file(const char *label, const char *path, uint32_t *matchCount) {
    const file_check_t result = check_file(label, path, FILE_TYPE_INDEX, false, indexHeader, indexVertex,
                                           [](IndexHeader &h) -> uint32_t { return h.getVertexCount(); });
    *matchCount = result == FILE_CHECK_OK ? indexHeader.getMatchCount() : 0;

    return result;
}


// ************** Repair

bool files_marked() {
    return copies_damaged() || bodyIndexDamaged || own_copies_marked();
}

void mark_missing_flash_copies() {
    char path[DATA_PATH_LENGTH];
    uint32_t missing = 0;

    for (uint8_t slot = 0; card_mounted() && flash_mounted() && slot < DATA_FILE_COUNT; slot++) {
        const data_file_t &file = DATA_FILES[slot];
        const bool carried = file_storage(file.fileType) == STORAGE_MASTER &&
                             DATA_SET_SD_COPIES < data_file_copies(file.fileType);
        const bool pathMade = carried && data_copy_path(DATA_SET_SD_COPIES, file.name, path, sizeof(path));

        if (!pathMade || file_exists(path)) {
            continue;
        }

        file_copy_health(slot, DATA_SET_SD_COPIES).damaged = true;
        missing++;
    }

    if (missing > 0) {
        LOG_ERROR("ER0558", "%lu masters missing from the flash, marked to be made again from the card",
                  (unsigned long) missing);
    }
}

// A repair of a copy of a data file: of the file of number among those of its type (the collection's), copy
typedef bool (*copy_repair_t)(uint8_t number, uint8_t copy);

// Every copy of one data file marked damaged, and the header copies of each set marked damaged: the file of fileType and
// number among the files of the type
static void repair_data_file(file_repair_counts_t &counts, const uint8_t fileType, const uint8_t number,
                             const copy_repair_t repair, const copy_repair_t repairHeaderCopies) {
    const uint8_t slot = data_file_slot(fileType, number);

    // No such file: a collection without a name index
    if (slot >= DATA_FILE_COUNT) {
        return;
    }

    for (uint8_t copy = 0; copy < data_file_copies(fileType); copy++) {
        // A card copy marked damaged waits for the card, in flash-only mode
        if (!file_copy_health(slot, copy).damaged || !data_copy_reachable(copy)) {
            continue;
        }

        const bool repaired = repair(number, copy);
        counts.copiesRepaired += repaired ? 1 : 0;
        counts.copiesFailed += repaired ? 0 : 1;
    }

    // The first copy of each set keeps the marks of the set's header copies
    const uint8_t firstCopies[] = { 0, DATA_SET_SD_COPIES };

    for (const uint8_t copy : firstCopies) {
        bool marked = false;

        if (copy >= data_file_copies(fileType)) {
            continue;
        }

        for (const bool headerCopyDamaged : file_copy_health(slot, copy).headerCopyDamaged) {
            marked = marked || headerCopyDamaged;
        }

        if (!marked || !data_copy_reachable(copy)) {
            continue;
        }

        const bool repaired = repairHeaderCopies(number, copy);
        counts.headerSetsRepaired += repaired ? 1 : 0;
        counts.headerSetsFailed += repaired ? 0 : 1;
    }
}

/*
 * The span a flash copy of the planets is given where it has none, as on an empty or formatted flash, whose header and
 * header copies are gone (the user, 2026-12-23: as much as possible made again on an empty flash): one year, the year
 * of the navigator's time, else the card's first; within the card's span, the whole of a card of less. The navigator
 * chooses another with Flash span
 */
static bool default_flash_span(uint32_t *start, uint16_t *days) {
    uint32_t cardStart = 0;
    uint32_t cardDays = 0;
    uint32_t cardYear = 0;
    uint32_t month = 0;
    uint32_t day = 0;

    const bool cardSpanned = solarSystemEphemeris.span(0, &cardStart, &cardDays);
    if (!cardSpanned) {
        return false;
    }

    calendar_date_of(cardStart, &cardYear, &month, &day);
    const uint32_t nowYear = get_now().year;

    for (const uint32_t year : { nowYear, cardYear }) {
        const uint32_t first = julian_day_number(year, 1, 1);
        const uint32_t next = julian_day_number(year + 1, 1, 1);

        if (year > 0 && first >= cardStart && next <= cardStart + cardDays) {
            *start = first;
            *days = (uint16_t) (next - first);
            return true;
        }
    }

    // A card of less than a year, as the self test's copies: the whole of it
    if (cardDays <= 366) {
        *start = cardStart;
        *days = (uint16_t) cardDays;
        return true;
    }

    return false;
}

// Whether copy is the flash's, and no header of it is left to give its span: the planets' or the eclipses'
template<typename F>
static bool spanless_flash_copy(F &file, const uint8_t copy) {
    uint32_t start = 0;
    uint32_t days = 0;

    return copy >= DATA_SET_SD_COPIES && !file.span(copy, &start, &days);
}

// The planets' flash copy repaired, or, with no span left, made afresh over the default span
static bool repair_planets(const uint8_t copy) {
    uint32_t start = 0;
    uint16_t days = 0;

    if (!spanless_flash_copy(solarSystemEphemeris, copy)) {
        return solarSystemEphemeris.repair(copy);
    }

    const bool spanFound = default_flash_span(&start, &days);
    LOG_STATUS("Planet ephemeris: the flash copy has no span left; %s", spanFound ? "made over one year" : "none found");

    // A span made is not damage repaired (DataFile::respan): the mark is cleared here, as the copy is now whole
    const bool made = spanFound && solarSystemEphemeris.respan(copy, start, days);
    file_copy_health(data_file_slot(FILE_TYPE_SOLAR_EPHEMERIS, 0), copy).damaged = !made;

    return made;
}

// The eclipses' flash copy repaired, or, with no span left, made afresh over the planets' span in the flash
static bool repair_eclipses(const uint8_t copy) {
    uint32_t start = 0;
    uint32_t planetDays = 0;

    if (!spanless_flash_copy(eclipseCalendar, copy)) {
        return eclipseCalendar.repair(copy);
    }

    const bool spanFound = solarSystemEphemeris.span(copy, &start, &planetDays) && planetDays <= UINT16_MAX;
    LOG_STATUS("Eclipses: the flash copy has no span left; %s", spanFound ? "made over the planets'" : "none found");

    const bool made = spanFound && eclipseCalendar.respan(copy, start, (uint16_t) planetDays);
    file_copy_health(data_file_slot(FILE_TYPE_JUPITER_ECLIPSES, 0), copy).damaged = !made;

    return made;
}

file_repair_counts_t repair_files() {
    file_repair_counts_t counts;
    LOG_STATUS("File repair started");

    repair_data_file(counts, FILE_TYPE_STAR_CATALOGUE, 0,
                     [](uint8_t, const uint8_t copy) -> bool { return starNames.repairStars(copy); },
                     [](uint8_t, const uint8_t copy) -> bool { return starNames.repairStarHeaderCopies(copy); });
    repair_data_file(counts, FILE_TYPE_STAR_POSITIONS, 0,
                     [](uint8_t, const uint8_t copy) -> bool { return starPositions.repair(copy); },
                     [](uint8_t, const uint8_t copy) -> bool { return starPositions.repairHeaderCopies(copy); });
    repair_data_file(counts, FILE_TYPE_SOLAR_EPHEMERIS, 0,
                     [](uint8_t, const uint8_t copy) -> bool { return repair_planets(copy); },
                     [](uint8_t, const uint8_t copy) -> bool { return solarSystemEphemeris.repairHeaderCopies(copy); });
    repair_data_file(counts, FILE_TYPE_SOLAR_CATALOGUE, 0,
                     [](uint8_t, const uint8_t copy) -> bool { return starNames.repairSolar(copy); },
                     [](uint8_t, const uint8_t copy) -> bool { return starNames.repairSolarHeaderCopies(copy); });

    repair_data_file(counts, FILE_TYPE_JUPITER_ECLIPSES, 0,
                     [](uint8_t, const uint8_t copy) -> bool { return repair_eclipses(copy); },
                     [](uint8_t, const uint8_t copy) -> bool { return eclipseCalendar.repairHeaderCopies(copy); });
    repair_data_file(counts, FILE_TYPE_MAGNETIC_MODEL, 0,
                     [](uint8_t, const uint8_t copy) -> bool { return magneticModel.repair(copy); },
                     [](uint8_t, const uint8_t copy) -> bool { return magneticModel.repairHeaderCopies(copy); });

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        repair_data_file(counts, FILE_TYPE_BACKGROUND_WAYPOINTS, number,
                         [](const uint8_t n, const uint8_t copy) -> bool { return collection(n).repairPlaces(copy); },
                         [](const uint8_t n, const uint8_t copy) -> bool {
                             return collection(n).repairPlacesHeaderCopies(copy);
                         });
        repair_data_file(counts, FILE_TYPE_BACKGROUND_INDEX, number,
                         [](const uint8_t n, const uint8_t copy) -> bool { return collection(n).repairIndex(copy); },
                         [](const uint8_t n, const uint8_t copy) -> bool {
                             return collection(n).repairIndexHeaderCopies(copy);
                         });
        repair_data_file(counts, FILE_TYPE_BACKGROUND_LOCATION_INDEX, number,
                         [](const uint8_t n, const uint8_t copy) -> bool {
                             return collection(n).repairLocationIndex(copy);
                         },
                         [](const uint8_t n, const uint8_t copy) -> bool {
                             return collection(n).repairLocationIndexHeaderCopies(copy);
                         });
        repair_data_file(counts, FILE_TYPE_BACKGROUND_LOCATION_LISTS, number,
                         [](const uint8_t n, const uint8_t copy) -> bool {
                             return collection(n).repairLocationLists(copy);
                         },
                         [](const uint8_t n, const uint8_t copy) -> bool {
                             return collection(n).repairLocationListsHeaderCopies(copy);
                         });
    }
    collections_done();

    // The body index is derived: rebuilt from the catalogues
    if (bodyIndexDamaged) {
        BodyIndex.initialise();
        counts.bodyIndexRebuilt = BodyIndex.getState() == RecordState::Synced ? 1 : 0;
        bodyIndexDamaged = counts.bodyIndexRebuilt == 0;
    }

    counts.userFilesDamaged = userFilesDamaged;

    // The navigator's own files, never while the self test repairs its own data copies
    if (!data_copies_testing()) {
        repair_own_copies(&counts.ownCopiesRepaired, &counts.ownCopiesFailed, &counts.ownFilesStartedOver);
    }

    // The copies checked again, joins and header copies included: a copy whose records are sound, but do not follow
    // each other, is marked again
    const bool anyTried = counts.copiesRepaired + counts.copiesFailed + counts.headerSetsRepaired +
                          counts.headerSetsFailed > 0;
    const file_check_counts_t after = anyTried ? check_data_files() : file_check_counts_t();
    counts.copiesStillBad = after.copiesBad;

    LOG_STATUS("File repair done: %d copies repaired, %d failed, %d sets of header copies repaired, %d failed, "
               "%d copies still bad; own files %d copies repaired, %d failed, %d files lost and started over",
               counts.copiesRepaired, counts.copiesFailed, counts.headerSetsRepaired, counts.headerSetsFailed,
               counts.copiesStillBad, counts.ownCopiesRepaired, counts.ownCopiesFailed, counts.ownFilesStartedOver);

    return counts;
}
