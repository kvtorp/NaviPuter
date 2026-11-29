//
// Created by kvtor on 01/11/2026.
//

#ifndef NAVIPUTER_STARS_PERSISTENCE_H
#define NAVIPUTER_STARS_PERSISTENCE_H
#include <stars_base.h>
#include <persistence.h>
#include <index.h>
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
extern BodyIndexFile BodyIndex;

#endif