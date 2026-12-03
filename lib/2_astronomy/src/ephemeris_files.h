//
// The files made by the Ephemeris scripts on the PC, read only here: the solar system ephemeris and catalogue,
// the star positions and catalogue
//

#ifndef NAVIPUTER_EPHEMERIS_FILES_H
#define NAVIPUTER_EPHEMERIS_FILES_H
#include <stars_types.h>
#include <records.h>

static const char *ASTRO_SOLAR_SYSTEM_EPHEMERIS PROGMEM = "/sd/navi/solar.bin";
static const char *ASTRO_SOLAR_SYSTEM_CATALOGUE PROGMEM = "/sd/navi/solar-catalog.bin";
static const char *ASTRO_STAR_EPHEMERIS PROGMEM = "/sd/navi/stars.bin";
static const char *ASTRO_STAR_CATALOGUE PROGMEM = "/sd/navi/stars-catalog.bin";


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

    uint8_t getStarIndex() const {
        return getByte(0);
    }

    file_string getStarName() const {
        return getString(1);
    }

protected:

    uint32_t getIndex() const override { return getStarIndex(); }
};

class StarPositionsHeader : public HeaderRecord<9> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }

    uint8_t getNumStars() const {
        return getByte(1);
    }

    uint32_t getStartYear() const {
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

    void readRecord(uint8_t star, uint8_t yearIndex);

    uint8_t getStarIndex() const {
        return getByte(0);
    }

    uint8_t getYearIndex() const {
        return getByte(1);
    }

    float getX() const {
        return getFloat(2);
    }

    float getY() const {
        return getFloat(6);
    }

    float getZ() const {
        return getFloat(10);
    }

    float getDistance() const {
        return getFloat(14);
    }

protected:

    StarPositionsHeader *header;

    uint32_t getIndex() const override { return getStarIndex() * header->getNumYears() + getYearIndex(); }
};


class SolarCatalogHeader : public  HeaderRecord<4> {
public:
    uint8_t getFileType() const {
        return getByte(0);
    }

    uint16_t getNumObjects() const {
        return getByte(1);
    }
};

class SolarCatalogBody : public  LineRecord<20, SolarCatalogHeader::bufferLength> {
public:

    uint8_t getBodyIndex() const {
        return getIndex();
    }

    uint8_t getUsed() const {
        return getByte(1);
    }

    file_string getName() const {
        return getString(2);
    }


protected:

    uint32_t getIndex() const override {
        return getByte(0);
    }

};


class PlanetsHeader : public HeaderRecord<9> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }

    uint32_t getJulianStart() const {
        return getInteger(1);
    }

    uint16_t getNumDays() const {
        return getShort(5);
    }
};


class PlanetsRecord : public LineRecord<101, PlanetsHeader::bufferLength> {
public:
    explicit PlanetsRecord(PlanetsHeader& header) {
        this->header = &header;
    }

    void readRecord(uint8_t bodyIndex, uint16_t dayOffset);

    uint8_t getBodyIndex() const {
        return getByte(0);
    }

    uint16_t getDayOffset() const {
        return getShort(1);
    }

    float getXCoefficient(const int order) const;

    float getYCoefficient(const int order) const;

    float getZCoefficient(const int order) const;

protected:

    PlanetsHeader *header;

    uint32_t getIndex() const override {
        return getBodyIndex() * header->getNumDays() + getDayOffset();
    }
};


/*
 * The layouts above are handwritten; the sizes are defined in NaviFication (file_formats_types.h, generated). A
 * definition that changes a size fails the build here, until the layout is brought into line.
 */
static_assert(StarCatalogueHeader::bufferLength == STAR_CATALOGUE_HEADER_SIZE, "Star catalogue header differs from NaviFication");
static_assert(StarCatalogueRecord::bufferLength == STAR_CATALOGUE_RECORD_SIZE, "Star catalogue record differs from NaviFication");
static_assert(StarPositionsHeader::bufferLength == STAR_POSITIONS_HEADER_SIZE, "Star positions header differs from NaviFication");
static_assert(StarPositionsRecord::bufferLength == STAR_POSITIONS_RECORD_SIZE, "Star positions record differs from NaviFication");
static_assert(SolarCatalogHeader::bufferLength == SOLAR_CATALOGUE_HEADER_SIZE, "Solar catalogue header differs from NaviFication");
static_assert(SolarCatalogBody::bufferLength == SOLAR_CATALOGUE_RECORD_SIZE, "Solar catalogue record differs from NaviFication");
static_assert(PlanetsHeader::bufferLength == SOLAR_EPHEMERIS_HEADER_SIZE, "Planets header differs from NaviFication");
static_assert(PlanetsRecord::bufferLength == SOLAR_EPHEMERIS_RECORD_SIZE, "Planets record differs from NaviFication");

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

#endif //NAVIPUTER_EPHEMERIS_FILES_H
