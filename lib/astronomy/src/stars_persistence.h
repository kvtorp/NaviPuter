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
        Serial.println(( STAR_INDEX(star) * header->getNumYears() + yearIndex ));
        this->readAt( STAR_INDEX(star) * header->getNumYears() + yearIndex );

        if (this->getState() != RecordState::Synced) {
        Serial.print("Trying to read index ");
        Serial.println("Read did not go well");
            return;
        }

        if (STAR_INDEX(star) != getStarIndex() || yearIndex != getYearIndex()) {
        Serial.print("Trying to read index ");
            Serial.println("Unaligned read");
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
            Serial.println("Unaligned read");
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
            Serial.println("Wrong state for getObservation");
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


class ObservationList {
public:

    void begin();
    void end();

    uint32_t getObservationCount();
    bool getObservation(uint32_t number, observation_t *observation);
    bool setObservation(uint32_t number, const observation_t *observation);
    bool addObservation(const observation_t *observation, uint32_t *number = nullptr);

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
extern Index BodyIndex;

#endif