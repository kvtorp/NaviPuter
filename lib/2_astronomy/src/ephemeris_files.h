//
// The files made by the NaviMeris scripts on the PC, read only here: the solar system ephemeris and catalogue,
// the star positions and catalogue
//

#ifndef NAVIPUTER_EPHEMERIS_FILES_H
#define NAVIPUTER_EPHEMERIS_FILES_H
#include <stars_types.h>
#include <file_formats.h>

static const char *ASTRO_SOLAR_SYSTEM_EPHEMERIS PROGMEM = "/sd/navi/solar.bin";
static const char *ASTRO_SOLAR_SYSTEM_CATALOGUE PROGMEM = "/sd/navi/solar-catalog.bin";
static const char *ASTRO_STAR_EPHEMERIS PROGMEM = "/sd/navi/stars.bin";
static const char *ASTRO_STAR_CATALOGUE PROGMEM = "/sd/navi/stars-catalog.bin";


/*
 * The layouts of the headers and records, with a getter for every field and the index rule, are generated from the
 * NaviFication definitions (file_formats.h). A field removed from the definitions fails the build where it is used.
 * The behaviour is added here.
 */
typedef StarCatalogueHeaderLayout StarCatalogueHeader;
typedef StarCatalogueRecordLayout StarCatalogueRecord;
typedef StarPositionsHeaderLayout StarPositionsHeader;
typedef SolarCatalogueHeaderLayout SolarCatalogHeader;
typedef SolarCatalogueRecordLayout SolarCatalogBody;
typedef SolarEphemerisHeaderLayout PlanetsHeader;

class StarPositionsRecord : public StarPositionsRecordLayout {
public:
    explicit StarPositionsRecord(StarPositionsHeader &header) : StarPositionsRecordLayout(header) { }

    void readRecord(uint8_t star, uint8_t yearIndex);
};

class PlanetsRecord : public SolarEphemerisRecordLayout {
public:
    explicit PlanetsRecord(PlanetsHeader &header) : SolarEphemerisRecordLayout(header) { }

    void readRecord(uint8_t bodyIndex, uint16_t dayOffset);

    float getXCoefficient(const int order) const;

    float getYCoefficient(const int order) const;

    float getZCoefficient(const int order) const;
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

#endif //NAVIPUTER_EPHEMERIS_FILES_H
