//
// Created by kvtor on 01/11/2026.
//

#ifndef NAVIPUTER_STARS_PERSISTENCE_H
#define NAVIPUTER_STARS_PERSISTENCE_H
#include <stars_base.h>
#include <persistence.h>
#include <index.h>
#include <fcntl.h>
#include "stars_fix.h"
#include <type_traits>

static const char *ASTRO_TOP_DIR PROGMEM = "/sd/navi";
static const char *ASTRO_SOLAR_SYSTEM_EPHEMERIS PROGMEM = "/sd/navi/solar.bin";
static const char *ASTRO_SOLAR_SYSTEM_CATALOGUE PROGMEM = "/sd/navi/solar-catalog.bin";
static const char *ASTRO_STAR_EPHEMERIS PROGMEM = "/sd/navi/stars.bin";
static const char *ASTRO_STAR_CATALOGUE PROGMEM = "/sd/navi/stars-catalog.bin";
static const char *INDEX_HEAVENLY_BODY PROGMEM = "/sd/navi/body.idx";
static const char *ASTRO_OBSERVATIONS PROGMEM = "/sd/navi/observations.bin";
static const char *ASTRO_INTERCEPTS PROGMEM = "/sd/navi/intercepts.bin";
static const char *ASTRO_FIXES PROGMEM = "/sd/navi/fixes.bin";
static const char *ASTRO_RESULTS PROGMEM = "/sd/navi/results.bin";
static const char *ASTRO_RESULT_OBSERVATIONS PROGMEM = "/sd/navi/result-observations.bin";
static const char *ASTRO_RESULT_INTERCEPTS PROGMEM = "/sd/navi/result-intercepts.bin";

static_assert(std::is_trivially_copyable<observation_t>::value, "observation_t is stored by memcpy");


class StarCatalogueHeader : public HeaderRecord<4> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }

    uint8_t getNumStars() const {
        return getByte(1);
    }
};

class StarCatalogueRecord : public LineRecord<19, StarCatalogueHeader::bufferLength> {
public:

    uint8_t getStarIndex() {
        return getByte(0);
    }

    file_string getStarName() {
        return getString(1);
    }

protected:

    uint32_t getIndex() override { return getStarIndex(); }
};

class StarPositionsHeader : public HeaderRecord<9> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }

    uint8_t getNumStars() const {
        return getByte(1);
    }

    uint32_t getStartYear() {
        return getInteger(2);
    }

    uint8_t getNumYears() const {
        return getByte(6);
    }
};

class StarPositionsRecord : public LineRecord<20, StarPositionsHeader::bufferLength> {
public:
    explicit StarPositionsRecord(StarPositionsHeader& header) : LineRecord() {
        this->header = &header;
    }

    void readRecord(uint8_t star, uint8_t yearIndex) {
        this->readAt( STAR_INDEX(star) * header->getNumYears() + yearIndex );

        if (this->getState() != RecordState::Synced) {
            LOG_ERROR("ER0301", "Star position record %u read failed", (unsigned) (STAR_INDEX(star) * header->getNumYears() + yearIndex));
            return;
        }

        if (STAR_INDEX(star) != getStarIndex() || yearIndex != getYearIndex()) {
            LOG_ERROR("ER0302", "Unaligned star position read");
            this->state = RecordState::Corrupt;
            return;
        }

        this->state = RecordState::Synced;

    }

    uint8_t getStarIndex() {
        return getByte(0);
    }

    uint8_t getYearIndex() {
        return getByte(1);
    }

    float getX() {
        return getFloat(2);
    }

    float getY() {
        return getFloat(6);
    }

    float getZ() {
        return getFloat(10);
    }

    float getDistance() {
        return getFloat(14);
    }

protected:

    StarPositionsHeader *header;

    uint32_t getIndex() override { return getStarIndex() * header->getNumYears() + getYearIndex(); }
};


class SolarCatalogHeader : public  HeaderRecord<4> {
public:
    uint8_t getFileType() {
        return getByte(0);
    }

    uint16_t getNumObjects() {
        return getByte(1);
    }
};

class SolarCatalogBody : public  LineRecord<20, SolarCatalogHeader::bufferLength> {
public:

    uint8_t getBodyIndex() {
        return getIndex();
    }

    uint8_t getUsed() {
        return getByte(1);
    }

    file_string getName() {
        return getString(2);
    }


protected:

    uint32_t getIndex() override {
        return getByte(0);
    }

};


class PlanetsHeader : public HeaderRecord<9> {
public:

    uint8_t getFileType() {
        return getByte(0);
    }

    uint32_t getJulianStart() {
        return getInteger(1);
    }

    uint16_t getNumDays() {
        return getShort(5);
    }
};


class PlanetsRecord : public LineRecord<101, PlanetsHeader::bufferLength> {
public:
    explicit PlanetsRecord(PlanetsHeader& header) {
        this->header = &header;
    }

    void readRecord(uint8_t bodyIndex, uint16_t dayOffset) {
        this->readAt(bodyIndex * header->getNumDays() + dayOffset);

        if (this->state != RecordState::Synced) {
            return;
        }

        if (bodyIndex != getBodyIndex() || dayOffset != getDayOffset()) {
            LOG_ERROR("ER0303", "Unaligned planet position read");
            this->state = RecordState::Corrupt;
            return;
        }

        this->state = RecordState::Synced;
    }

    uint8_t getBodyIndex() const {
        return getByte(0);
    }

    uint16_t getDayOffset() const {
        return getShort(1);
    }

    float getXCoefficient(const int order) const {
        if (order < 0 || order > CHEBYSHEV_DEGREE) {
            return 0;
        }

        return getFloat(3 + order * sizeof(float));
    }

    float getYCoefficient(const int order) const {
        if (order < 0 || order > CHEBYSHEV_DEGREE) {
            return 0;
        }

        return getFloat(3 + (8 + order) * sizeof(float));
    }

    float getZCoefficient(const int order) const {
        if (order < 0 || order > CHEBYSHEV_DEGREE) {
            return 0;
        }

        return getFloat(3 + (16 + order) * sizeof(float));
    }

protected:

    PlanetsHeader *header;

    uint32_t getIndex() override {
        return getBodyIndex() * header->getNumDays() + getDayOffset();
    }
};


/***
 * Observations header:
 * File type 1 byte
 * Number of observations 4 bytes
 * Checksum 2 bytes
 */
class ObservationsHeader : public HeaderRecord<7> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType() {
        updateByte(0, FILE_TYPE_OBSERVATIONS);
    }

    uint32_t getObservationCount() const {
        return getInteger(1);
    }
    void setObservationCount(const uint32_t count) {
        updateInteger(1, count);
    }

    void saveHeader() {
        save();
    }
};

/***
 * Observation line:
 * Observation number 4 bytes
 * observation_t sizeof(observation_t) bytes, raw memory image
 * Checksum 2 bytes
 *
 * Being a raw image, any change to observation_t invalidates existing files. Once the device is in use by others,
 * a change to observation_t should increment FILE_TYPE_OBSERVATIONS (and possibly provide a conversion).
 */
class ObservationRecord : public LineRecord<4 + sizeof(observation_t) + 2, ObservationsHeader::bufferLength> {
public:

    uint32_t getObservationNumber() const {
        return getInteger(0);
    }
    void setObservationNumber(const uint32_t number) {
        updateInteger(0, number);
    }

    bool getObservation(observation_t *observation) const {
        if (state == RecordState::Empty || state == RecordState::Corrupt) {
            LOG_ERROR("ER0304", "Wrong state for getObservation");
            return false;
        }

        memcpy(observation, buffer + OBSERVATION_OFFSET, sizeof(observation_t));
        return true;
    }
    void setObservation(const observation_t *observation) {
        memcpy(buffer + OBSERVATION_OFFSET, observation, sizeof(observation_t));
        state = ( state == RecordState::Empty || state == RecordState::New ) ? RecordState::New : RecordState::Updated;
    }

    void saveObservation() {
        save();
    }

protected:
    static constexpr size_t OBSERVATION_OFFSET = 4;

    uint32_t getIndex() override { return getObservationNumber(); }
};


/***
 * Intercepts header:
 * File type 1 byte
 * Number of intercepts 4 bytes
 * Checksum 2 bytes
 */
class InterceptsHeader : public HeaderRecord<7> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType() {
        updateByte(0, FILE_TYPE_INTERCEPTS);
    }

    uint32_t getInterceptCount() const {
        return getInteger(1);
    }
    void setInterceptCount(const uint32_t count) {
        updateInteger(1, count);
    }

    void saveHeader() {
        save();
    }
};

/***
 * Intercept line:
 * Intercept index 4 bytes
 * Left observation index 4 bytes
 * Right observation index 4 bytes
 * In use 1 byte, 0 or 1
 * Intercept, earth-fixed geocentric location, 3 doubles, 24 bytes
 * Checksum 2 bytes
 */
class InterceptRecord : public LineRecord<39, InterceptsHeader::bufferLength> {
public:

    uint32_t getInterceptIndex() const {
        return getInteger(0);
    }
    void setInterceptIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    uint32_t getLeftObservation() const {
        return getInteger(4);
    }
    uint32_t getRightObservation() const {
        return getInteger(8);
    }
    void setObservations(const uint32_t left, const uint32_t right) {
        updateInteger(4, left);
        updateInteger(8, right);
    }

    bool getInUse() const {
        return getByte(12) != 0;
    }
    void setInUse(const bool inUse) {
        updateByte(12, inUse ? 1 : 0);
    }

    Vector3D getIntercept() const {
        return { .x = getDouble(13), .y = getDouble(21), .z = getDouble(29) };
    }
    void setIntercept(const Vector3D &intercept) {
        updateDouble(13, intercept.x);
        updateDouble(21, intercept.y);
        updateDouble(29, intercept.z);
    }

    void saveIntercept() {
        save();
    }

protected:

    uint32_t getIndex() override { return getInterceptIndex(); }
};


/*
 * The intercepts computed from the observation list. Recreated from scratch by every computation.
 */
class InterceptList {
public:

    // Deletes any existing file and starts a new, empty one, left open; end() closes it
    bool create();
    // Opens the existing file; end() closes it
    bool begin();
    void end();

    // These require the list to be open, by create() or begin()
    uint32_t getInterceptCount();
    bool getIntercept(uint32_t number, Vector3D *intercept);
    // The observations an intercept was made from, and whether it is in use
    bool getUsage(uint32_t number, uint32_t *leftObservation, uint32_t *rightObservation, bool *inUse);
    bool setInUse(uint32_t number, bool inUse);

    // Adds an intercept made from the two observations; returns its index in number
    bool addIntercept(uint32_t leftObservation, uint32_t rightObservation, const Vector3D &intercept, bool inUse,
                      uint32_t *number);

    // Deletes the intercepts file
    bool clear();

private:

    InterceptsHeader header;
    InterceptRecord record;
    RecordState state = RecordState::Empty;
    int fileDescriptor = -1;
};


/***
 * Fixes header:
 * File type 1 byte
 * Number of fixes 4 bytes
 * Checksum 2 bytes
 */
class FixesHeader : public HeaderRecord<7> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType() {
        updateByte(0, FILE_TYPE_FIXES);
    }

    uint32_t getFixCount() const {
        return getInteger(1);
    }
    void setFixCount(const uint32_t count) {
        updateInteger(1, count);
    }

    void saveHeader() {
        save();
    }
};

/***
 * Fix line, one position estimate per calculation pass:
 * Fix index 4 bytes
 * Number of inliers used 4 bytes
 * Location, earth-fixed geocentric, 3 doubles, 24 bytes
 * Checksum 2 bytes
 */
class FixRecord : public LineRecord<34, FixesHeader::bufferLength> {
public:

    uint32_t getFixIndex() const {
        return getInteger(0);
    }
    void setFixIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    uint32_t getInlierCount() const {
        return getInteger(4);
    }
    void setInlierCount(const uint32_t count) {
        updateInteger(4, count);
    }

    Vector3D getLocation() const {
        return { .x = getDouble(8), .y = getDouble(16), .z = getDouble(24) };
    }
    void setLocation(const Vector3D &location) {
        updateDouble(8, location.x);
        updateDouble(16, location.y);
        updateDouble(24, location.z);
    }

    void saveFix() {
        save();
    }

protected:

    uint32_t getIndex() override { return getFixIndex(); }
};


/*
 * The position estimates of a calculation, in order, to show the convergence. Recreated by every calculation.
 */
class FixList {
public:

    // Deletes any existing file and starts a new, empty one, left open; end() closes it
    bool create();
    void end();

    // Adds a fix; returns its index in number
    bool addFix(uint32_t inlierCount, const Vector3D &location, uint32_t *number);

    // Deletes the fixes file
    bool clear();

private:

    FixesHeader header;
    FixRecord record;
    RecordState state = RecordState::Empty;
    int fileDescriptor = -1;
};


/*
 * The result log: an audit log of every calculation, never rewritten, kept when observations are cleared. Three
 * append-only files: the results, and for each result a copy of every observation in the list, and its pool
 * intercepts. A result points to its first observation and intercept, and holds how many there are.
 */

// One calculation
typedef struct result_entry_t {
    timepoint_t earliestObservation; // Time of the earliest observation logged with it, to the second; zero if none
    fix_result_t fix;
    uint32_t firstObservation = 0;  // In the result observations file
    uint32_t observationCount = 0;
    uint32_t firstIntercept = 0;    // In the result intercepts file
    uint32_t interceptCount = 0;
} result_entry_t;

// One observation as it was at a calculation. The reduction is the one at the fix; all zero without one, or for an
// observation that could not be reduced
typedef struct result_observation_t {
    uint32_t number = 0;            // In the observation list, at the time
    uint8_t state = 0;              // observation_t state, the verdict included
    uint8_t body = SOLAR_INVALID;
    timepoint_t time;               // Date and time to the second are kept
    double rawSight = 0;            // Radians, as entered
    int8_t limb = LIMB_CENTER;
    double indexCompensation = 0;   // Radians
    double heightOfEye = 0;         // Meters
    double observedAltitude = 0;    // Radians, geocentric: dip, refraction, limb and parallax applied
    double azimuth = 0;             // Radians, true, from the fix
    double rightAscension = 0;      // Radians, apparent, of date
    double declination = 0;         // Radians, apparent, of date
    double greenwichHourAngle = 0;  // Radians
    double residual = 0;            // nm, observed minus computed altitude at the fix: positive is towards the body
} result_observation_t;

// One pool intercept of a calculation, at its final location
typedef struct result_intercept_t {
    uint32_t leftObservation = 0;   // Numbers in the observation list, at the time
    uint32_t rightObservation = 0;
    bool averaged = false;          // Averaged into the fix in the last iteration
    Vector3D location = {};         // Earth-fixed geocentric unit vector
} result_intercept_t;


/***
 * Header of each result log file:
 * File type 1 byte
 * Number of lines 4 bytes
 * Checksum 2 bytes
 */
class ArchiveHeader : public HeaderRecord<7> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType(const uint8_t fileType) {
        updateByte(0, fileType);
    }

    uint32_t getLineCount() const {
        return getInteger(1);
    }
    void setLineCount(const uint32_t count) {
        updateInteger(1, count);
    }

    void saveHeader() {
        save();
    }
};

/***
 * Result line:
 * Result index 4 bytes
 * Earliest observation: year 2 bytes, month, day, hour, minute, second 1 byte each
 * Outcome 1 byte, shape 1 byte, legendary 1 byte
 * Latitude, longitude 8 bytes each, degrees geodetic
 * Location, earth-fixed geocentric, 3 doubles, 24 bytes
 * CEP50, CEP75 8 bytes each, nm; shape ratio 8 bytes; shape ratio threshold 8 bytes
 * Sights, inaccurate, suspect, used, intercepts, pool, averaged, iterations 4 bytes each
 * First observation, observation count, first intercept, intercept count 4 bytes each
 * Checksum 2 bytes
 */
class ResultRecord : public LineRecord<136, ArchiveHeader::bufferLength> {
public:
    typedef result_entry_t entry_t;

    uint32_t getLineIndex() const {
        return getInteger(0);
    }
    void setLineIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    void setEntry(const result_entry_t &entry) {
        const fix_result_t &fix = entry.fix;

        updateShort(4, entry.earliestObservation.year);
        updateByte(6, entry.earliestObservation.month);
        updateByte(7, entry.earliestObservation.day);
        updateByte(8, entry.earliestObservation.hour);
        updateByte(9, entry.earliestObservation.minute);
        updateByte(10, entry.earliestObservation.second);
        updateByte(11, fix.outcome);
        updateByte(12, fix.shape);
        updateByte(13, fix.legendary ? 1 : 0);
        updateDouble(14, fix.position.latitude);
        updateDouble(22, fix.position.longitude);
        updateDouble(30, fix.position.location.x);
        updateDouble(38, fix.position.location.y);
        updateDouble(46, fix.position.location.z);
        updateDouble(54, fix.cep50);
        updateDouble(62, fix.cep75);
        updateDouble(70, fix.shapeRatio);
        updateDouble(78, fix.shapeRatioThreshold);
        updateInteger(86, fix.sightCount);
        updateInteger(90, fix.inaccurateCount);
        updateInteger(94, fix.suspectCount);
        updateInteger(98, fix.usedCount);
        updateInteger(102, fix.interceptCount);
        updateInteger(106, fix.poolCount);
        updateInteger(110, fix.selectedCount);
        updateInteger(114, fix.iterations);
        updateInteger(118, entry.firstObservation);
        updateInteger(122, entry.observationCount);
        updateInteger(126, entry.firstIntercept);
        updateInteger(130, entry.interceptCount);
    }

    void getEntry(result_entry_t *entry) const {
        fix_result_t *fix = &entry->fix;

        entry->earliestObservation.year = getShort(4);
        entry->earliestObservation.month = getByte(6);
        entry->earliestObservation.day = getByte(7);
        entry->earliestObservation.hour = getByte(8);
        entry->earliestObservation.minute = getByte(9);
        entry->earliestObservation.second = getByte(10);
        fix->outcome = static_cast<decltype(fix->outcome)>(getByte(11));
        fix->shape = static_cast<decltype(fix->shape)>(getByte(12));
        fix->legendary = getByte(13) != 0;
        fix->position.latitude = getDouble(14);
        fix->position.longitude = getDouble(22);
        fix->position.location = { .x = getDouble(30), .y = getDouble(38), .z = getDouble(46) };
        fix->cep50 = getDouble(54);
        fix->cep75 = getDouble(62);
        fix->shapeRatio = getDouble(70);
        fix->shapeRatioThreshold = getDouble(78);
        fix->sightCount = getInteger(86);
        fix->inaccurateCount = getInteger(90);
        fix->suspectCount = getInteger(94);
        fix->usedCount = getInteger(98);
        fix->interceptCount = getInteger(102);
        fix->poolCount = getInteger(106);
        fix->selectedCount = getInteger(110);
        fix->iterations = getInteger(114);
        entry->firstObservation = getInteger(118);
        entry->observationCount = getInteger(122);
        entry->firstIntercept = getInteger(126);
        entry->interceptCount = getInteger(130);
    }

    // Flushed by the archive before its header is written
    void saveLine() {
        save(false);
    }

protected:

    uint32_t getIndex() override { return getLineIndex(); }
};

/***
 * Result observation line:
 * Line index 4 bytes
 * Number in the observation list 4 bytes
 * State 1 byte, body 1 byte
 * Time: year 2 bytes, month, day, hour, minute, second 1 byte each
 * Raw sight 8 bytes, limb 1 byte, index compensation 8 bytes, height of eye 8 bytes
 * Observed altitude, azimuth, right ascension, declination, Greenwich hour angle, residual 8 bytes each
 * Checksum 2 bytes
 */
class ResultObservationRecord : public LineRecord<92, ArchiveHeader::bufferLength> {
public:
    typedef result_observation_t entry_t;

    uint32_t getLineIndex() const {
        return getInteger(0);
    }
    void setLineIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    void setEntry(const result_observation_t &entry) {
        updateInteger(4, entry.number);
        updateByte(8, entry.state);
        updateByte(9, entry.body);
        updateShort(10, entry.time.year);
        updateByte(12, entry.time.month);
        updateByte(13, entry.time.day);
        updateByte(14, entry.time.hour);
        updateByte(15, entry.time.minute);
        updateByte(16, entry.time.second);
        updateDouble(17, entry.rawSight);
        updateByte(25, static_cast<uint8_t>(entry.limb));
        updateDouble(26, entry.indexCompensation);
        updateDouble(34, entry.heightOfEye);
        updateDouble(42, entry.observedAltitude);
        updateDouble(50, entry.azimuth);
        updateDouble(58, entry.rightAscension);
        updateDouble(66, entry.declination);
        updateDouble(74, entry.greenwichHourAngle);
        updateDouble(82, entry.residual);
    }

    void getEntry(result_observation_t *entry) const {
        entry->number = getInteger(4);
        entry->state = getByte(8);
        entry->body = getByte(9);
        entry->time.year = getShort(10);
        entry->time.month = getByte(12);
        entry->time.day = getByte(13);
        entry->time.hour = getByte(14);
        entry->time.minute = getByte(15);
        entry->time.second = getByte(16);
        entry->rawSight = getDouble(17);
        entry->limb = static_cast<int8_t>(getByte(25));
        entry->indexCompensation = getDouble(26);
        entry->heightOfEye = getDouble(34);
        entry->observedAltitude = getDouble(42);
        entry->azimuth = getDouble(50);
        entry->rightAscension = getDouble(58);
        entry->declination = getDouble(66);
        entry->greenwichHourAngle = getDouble(74);
        entry->residual = getDouble(82);
    }

    void saveLine() {
        save(false);
    }

protected:

    uint32_t getIndex() override { return getLineIndex(); }
};

/***
 * Result intercept line:
 * Line index 4 bytes
 * Left and right observation numbers in the observation list 4 bytes each
 * Averaged 1 byte, 0 or 1
 * Location, earth-fixed geocentric, 3 doubles, 24 bytes
 * Checksum 2 bytes
 */
class ResultInterceptRecord : public LineRecord<39, ArchiveHeader::bufferLength> {
public:
    typedef result_intercept_t entry_t;

    uint32_t getLineIndex() const {
        return getInteger(0);
    }
    void setLineIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    void setEntry(const result_intercept_t &entry) {
        updateInteger(4, entry.leftObservation);
        updateInteger(8, entry.rightObservation);
        updateByte(12, entry.averaged ? 1 : 0);
        updateDouble(13, entry.location.x);
        updateDouble(21, entry.location.y);
        updateDouble(29, entry.location.z);
    }

    void getEntry(result_intercept_t *entry) const {
        entry->leftObservation = getInteger(4);
        entry->rightObservation = getInteger(8);
        entry->averaged = getByte(12) != 0;
        entry->location = { .x = getDouble(13), .y = getDouble(21), .z = getDouble(29) };
    }

    void saveLine() {
        save(false);
    }

protected:

    uint32_t getIndex() override { return getLineIndex(); }
};


/*
 * An append-only file of one record type. Lines are appended without flushing; commit flushes them and then counts
 * them in the header, so an interrupted append leaves uncounted lines, never a counted missing one.
 */
template<typename RECORD>
class ArchiveFile {
public:
    typedef typename RECORD::entry_t entry_t;

    ArchiveFile(const char *path, const uint8_t fileType) : path(path), fileType(fileType) { }

    // Opens the file, creating it if there is none. Returns false if it cannot be opened, or is not of this type
    bool open() {
        const bool exists = access(path, F_OK) == 0;
        state = RecordState::Corrupt;
        fileDescriptor = exists ? ::open(path, O_RDWR) : ::open(path, O_RDWR | O_CREAT | O_EXCL);

        if (fileDescriptor < 0) {
            LOG_ERROR("ER0376", "Could not open result log file %s", path);
            return false;
        }

        header.setFileDescriptor(fileDescriptor);
        record.setFileDescriptor(fileDescriptor);
        header.reset();

        if (!exists) {
            header.setFileType(fileType);
            header.setLineCount(0);
            header.saveHeader();
        } else {
            header.read();
        }

        if (header.getState() != RecordState::Synced || header.getFileType() != fileType) {
            LOG_ERROR("ER0377", "Result log file %s has no valid header", path);
            close();
            return false;
        }

        count = header.getLineCount();
        state = RecordState::Synced;
        return true;
    }

    void close() {
        ::close(fileDescriptor);
        fileDescriptor = -1;
        state = RecordState::Empty;
    }

    // Lines in the file, the appended but not yet committed ones included
    uint32_t getCount() const {
        return count;
    }

    bool append(const entry_t &entry) {
        if (state != RecordState::Synced) {
            LOG_ERROR("ER0378", "Result log file %s not available for append", path);
            return false;
        }

        record.reset();
        record.setLineIndex(count);
        record.setEntry(entry);
        record.saveLine();

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER0379", "Result log line %lu could not be written to %s", (unsigned long) count, path);
            return false;
        }

        count++;
        return true;
    }

    bool commit() {
        if (state != RecordState::Synced) {
            LOG_ERROR("ER0380", "Result log file %s not available for commit", path);
            return false;
        }

        const int syncedFile = fsync(fileDescriptor);

        if (syncedFile != 0) {
            LOG_ERROR("ER0381", "Result log file %s lines could not be flushed", path);
            return false;
        }

        header.setLineCount(count);
        header.saveHeader();

        if (header.getState() != RecordState::Synced) {
            LOG_ERROR("ER0382", "Result log file %s header could not be written", path);
            state = RecordState::Corrupt;
            return false;
        }

        return true;
    }

    bool get(const uint32_t number, entry_t *entry) {
        if (state != RecordState::Synced) {
            LOG_ERROR("ER0383", "Result log file %s not available for reading", path);
            return false;
        }

        if (number >= header.getLineCount()) {
            LOG_ERROR("ER0384", "Line %lu not in result log file %s", (unsigned long) number, path);
            return false;
        }

        record.reset();
        record.readAt(number);

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER0385", "Line %lu of result log file %s could not be read", (unsigned long) number, path);
            return false;
        }

        record.getEntry(entry);
        return true;
    }

private:

    const char *path;
    const uint8_t fileType;
    ArchiveHeader header;
    RECORD record;
    RecordState state = RecordState::Empty;
    int fileDescriptor = -1;
    uint32_t count = 0;
};


class ResultLog {
public:

    ArchiveFile<ResultRecord> results = ArchiveFile<ResultRecord>(ASTRO_RESULTS, FILE_TYPE_RESULTS);
    ArchiveFile<ResultObservationRecord> observations =
        ArchiveFile<ResultObservationRecord>(ASTRO_RESULT_OBSERVATIONS, FILE_TYPE_RESULT_OBSERVATIONS);
    ArchiveFile<ResultInterceptRecord> intercepts =
        ArchiveFile<ResultInterceptRecord>(ASTRO_RESULT_INTERCEPTS, FILE_TYPE_RESULT_INTERCEPTS);

    // Opens all three files; false if any cannot be opened, and then none is left open
    bool begin();
    void end();

    // Observations and intercepts first, then the results, so that a result never points past the lines it has
    bool commit();
};


/*
 * Number of vertices in a completed body index. An index with fewer is incomplete, and is rebuilt.
 * Taken from the completed index built from the current catalogues (info/body.idx: 348 vertices, 59515 bytes).
 * A change to the catalogues changes this number; file diagnostics log the vertex count of the index on the card.
 */
constexpr uint32_t BODY_INDEX_MINIMUM_VERTICES = 348;

/*
 * The index of heavenly body names, built from the star and solar system catalogues.
 */
class BodyIndexFile : public Index {
public:
    explicit BodyIndexFile(const char *fn) : Index(fn) { }

    // As Index::initialise; an index that cannot be opened, or has fewer vertices than a completed index, is
    // deleted and rebuilt from the catalogues
    void initialise() override;

private:
    void rebuild();
    void wrapRebuild();

    bool addStars();
    bool wrapAddStars(int fileDescriptor);
    bool addSolarBodies();
    bool wrapAddSolarBodies(int fileDescriptor);
};


class ObservationList {
public:

    void begin();
    void end();

    uint32_t getObservationCount();
    bool getObservation(uint32_t number, observation_t *observation);
    bool setObservation(uint32_t number, const observation_t *observation);
    bool addObservation(const observation_t *observation, uint32_t *number = nullptr);
    // Removes an observation; the ones after it move up one number
    bool deleteObservation(uint32_t number);

    // Deletes the observations file; a new one is made on next use
    bool clear();

private:

    ObservationsHeader header;
    ObservationRecord record;
    RecordState state = RecordState::Empty;
    int fileDescriptor = -1;

    void initialise();

    // Open the file if it is not open; returns whether it was opened here, and must be closed again by endLazily
    bool beginLazily();
    void endLazily(bool lazy);

    uint32_t wrapGetObservationCount();
    bool wrapGetObservation(uint32_t number, observation_t *observation);
    bool wrapSetObservation(uint32_t number, const observation_t *observation);
    bool wrapAddObservation(const observation_t *observation, uint32_t *number);
    bool wrapDeleteObservation(uint32_t number);
};


class SolarSystemEphemeris {
public:
    SolarSystemEphemeris();

    void begin();
    void end();

    void getCoefficients(uint8_t body, timepoint_t timepoint, coefficient_result *result);

private:

    PlanetsHeader header;
    PlanetsRecord record;
    RecordState state = RecordState::Empty;
    int fileDescriptor = -1;

};

class StarPositions {
public:
    StarPositions();

    void begin();
    void end();

    position_result getPosition(uint8_t star, uint32_t year);

private:

    StarPositionsHeader header;
    StarPositionsRecord record;
    RecordState state = RecordState::Empty;
    int fileDescriptor = -1;

};


class HeavenlyBodies {
public:

    file_string getName(uint8_t body);

private:
    SolarCatalogBody solar = SolarCatalogBody();
    StarCatalogueRecord star = StarCatalogueRecord();
    int fileDescriptor = -1;

    file_string getStarName(uint8_t body);
    file_string getSolarName(uint8_t body);

    void openStarFile();
    void openSolarFile();
    void closeFile();

};


extern SolarSystemEphemeris solarSystemEphemeris;
extern StarPositions starPositions;
extern HeavenlyBodies starNames;
extern ObservationList observationList;
extern InterceptList interceptList;
extern FixList fixList;
extern ResultLog resultLog;
extern BodyIndexFile BodyIndex;

#endif