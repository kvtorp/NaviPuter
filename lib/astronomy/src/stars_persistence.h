//
// Created by kvtor on 01/11/2026.
//

#ifndef NAVIPUTER_STARS_PERSISTENCE_H
#define NAVIPUTER_STARS_PERSISTENCE_H
#include <persistence.h>

static const char *ASTRO_TOP_DIR PROGMEM = "/navi";
static const char *ASTRO_SOLAR_SYSTEM_EPHEMERIS PROGMEM = "/navi/solar.bin";
static const char *ASTRO_STAR_EPHEMERIS PROGMEM = "/navi/stars.bin";
static const char *ASTRO_STAR_CATALOGUE PROGMEM = "/navi/star-catalog.bin";


class StarCatalogueHeader : public HeaderRecord<4> {
public:
    explicit StarCatalogueHeader(const int fd)
        : HeaderRecord(fd) {
    }

    uint8_t getFileType() const {
        return getByte(0);
    }

    uint8_t getNumStars() const {
        return getByte(1);
    }
};

class StarCatalogueRecord : public LineRecord<19, StarCatalogueHeader::bufferLength> {
public:

    explicit StarCatalogueRecord(const int fd)
        : LineRecord(fd) {
    }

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
    explicit StarPositionsHeader(const int fd)
        : HeaderRecord(fd) {
    }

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
    explicit StarPositionsRecord(const int fd, StarPositionsHeader& header)
        : LineRecord(fd) {
        this->header = &header;
    }

    void readRecord(uint8_t star, uint8_t yearIndex) {
        this->readAt( STAR_INDEX(star) * header->getNumYears() + yearIndex );

        if (this->getState() != RecordState::Synced) {
            return;
        }

        if (STAR_INDEX(star) != getStarIndex() || yearIndex != getYearIndex()) {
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

    uint32_t getIndex() override { return getStarIndex(); }
};


class PlanetsHeader : public HeaderRecord<9> {
public:
    explicit PlanetsHeader(const int fd)
        : HeaderRecord(fd) {
    }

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
    explicit PlanetsRecord(const int fd, PlanetsHeader& header)
        : LineRecord(fd) {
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



#endif