//
// The files made by NaviMeris on the PC, read only here: the solar system ephemeris and catalogue, the star positions
// and catalogue. Each is kept in several copies (data_copy_path in records.h); the classes here read every record from
// the first copy holding it sound, so what uses them never has to know there are copies.
//

#ifndef NAVIPUTER_EPHEMERIS_FILES_H
#define NAVIPUTER_EPHEMERIS_FILES_H
#include <stars_types.h>
#include <file_formats.h>
#include <data_files.h>


/*
 * The layouts of the headers and records, with a getter for every field and the index rule, are generated from the
 * NaviFication definitions (file_formats.h). A field removed from the definitions fails the build where it is used.
 * The behaviour is added here.
 */
typedef StarCatalogueHeaderLayout StarCatalogueHeader;
typedef StarCatalogueRecordLayout StarCatalogueRecord;
typedef StarPositionsHeaderLayout StarPositionsHeader;
typedef StarPositionsRecordLayout StarPositionsRecord;
typedef SolarCatalogueHeaderLayout SolarCatalogHeader;
typedef SolarCatalogueRecordLayout SolarCatalogBody;
typedef SolarEphemerisHeaderLayout PlanetsHeader;

class PlanetsRecord : public SolarEphemerisRecordLayout {
public:
    explicit PlanetsRecord(PlanetsHeader &header) : SolarEphemerisRecordLayout(header) { }

    float getXCoefficient(const int order) const;

    float getYCoefficient(const int order) const;

    float getZCoefficient(const int order) const;
};

// How many records each file holds, by its header: what a copy's length is checked against
uint32_t star_catalogue_records(const StarCatalogueHeader &header);
uint32_t star_positions_records(const StarPositionsHeader &header);
uint32_t solar_catalogue_records(const SolarCatalogHeader &header);
uint32_t planets_records(const PlanetsHeader &header);

// The planet ephemeris holds this many bodies, each for every day of its span
constexpr uint32_t EPHEMERIS_BODIES = 8;


/*
 * begin() and end() make a session of many reads, in which the copy read from stays open. Without one, each read
 * opens a copy and closes it again. Sessions nest: the copy closes when the outermost ends, so a computation of many
 * almanacs, each a session of its own, keeps it open throughout.
 */
class SolarSystemEphemeris {
public:
    SolarSystemEphemeris();

    void begin();
    void end();

    // From the first copy whose span holds the date, and holds the record sound. OutOfBounds when no copy spans it
    void getCoefficients(uint8_t body, timepoint_t timepoint, coefficient_result *result);

    // Repairs a copy from the others, each record rebased to its day in this copy's span (DataFile::repair), and the
    // header copies of its set that are marked damaged
    bool repair(uint8_t copy);
    bool repairHeaderCopies(uint8_t copy);

    // The span of the set of copy, from the first of its copies that checks out: false, and none, if none does
    bool span(uint8_t copy, uint32_t *julianStart, uint32_t *days);

    /*
     * Gives the set of copy the days from julianStart, as the navigator chooses the flash set's: its copies rebuilt
     * from the other sets' (DataFile::respan), which must span them. True if every record was rebuilt sound
     */
    bool respan(uint8_t copy, uint32_t julianStart, uint16_t days);

private:
    DataFile<PlanetsHeader> file;
    PlanetsRecord record;
    uint8_t sessions = 0;
};

class StarPositions {
public:
    StarPositions();

    void begin();
    void end();

    // From the first copy whose span holds the year, and holds the record sound. OutOfBounds when no copy spans it
    position_result getPosition(uint8_t star, uint32_t year);

    // Repairs a copy from the others, each record rebased to its year in this copy's span (DataFile::repair), and the
    // header copies of its set that are marked damaged
    bool repair(uint8_t copy);
    bool repairHeaderCopies(uint8_t copy);

private:
    DataFile<StarPositionsHeader> file;
    StarPositionsRecord record;
    bool session = false;
};


// The star and solar system catalogues
class HeavenlyBodies {
public:
    HeavenlyBodies();

    // The name of a body; "?" when no copy of its catalogue holds it sound
    file_string getName(uint8_t body);

    // The number of stars, and of solar system bodies, in the catalogues; 0 when no copy can be read
    uint32_t countStars();
    uint32_t countSolarBodies();

    // A catalogue record, by its index: false when no copy holds it sound
    bool readStar(uint8_t starIndex, StarCatalogueRecord &star);
    bool readSolarBody(uint8_t solarIndex, SolarCatalogBody &body);

    // Records found not sound in a copy since the device started: on the first read, and when read again
    uint32_t firstReadsFailed() const;
    uint32_t readsAgainFailed() const;

    // Repairs a copy of a catalogue from the others, which hold it the same (DataFile::repair), and the header copies of
    // its set that are marked damaged
    bool repairStars(uint8_t copy);
    bool repairSolar(uint8_t copy);
    // Each catalogue's header copies on their own: on an empty flash the solar catalogue's copy is made after the
    // star catalogue's, and its header copies can only be repaired after it
    bool repairStarHeaderCopies(uint8_t copy);
    bool repairSolarHeaderCopies(uint8_t copy);

private:
    DataFile<StarCatalogueHeader> stars;
    DataFile<SolarCatalogHeader> solar;
    StarCatalogueRecord starRecord = StarCatalogueRecord();
    SolarCatalogBody solarRecord = SolarCatalogBody();
};


extern SolarSystemEphemeris solarSystemEphemeris;
extern StarPositions starPositions;
extern HeavenlyBodies starNames;

#endif //NAVIPUTER_EPHEMERIS_FILES_H
