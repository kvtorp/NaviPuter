//
// The eclipses of Jupiter's moons (NaviFication formats/jupiter_eclipses.toml), made by NaviMeris: each moment a moon
// goes out in the planet's shadow, or comes back. The same for every observer, so a clock in the sky. Kept in copies as
// the ephemeris is, and read from the first that holds it sound.
//

#ifndef NAVIPUTER_ECLIPSE_CALENDAR_H
#define NAVIPUTER_ECLIPSE_CALENDAR_H

#include <basic_types.h>
#include <file_formats.h>
#include <data_files.h>

typedef JupiterEclipsesHeaderLayout EclipsesHeader;
typedef JupiterEclipsesRecordLayout EclipseRecord;

// How many records the file holds, by its header
uint32_t eclipses_records(const EclipsesHeader &header);

// Jupiter's moons, as an event numbers them
constexpr uint8_t MOON_IO = 1;
constexpr uint8_t MOON_CALLISTO = 4;

// The places of a map of the moons on either side of the planet
constexpr uint8_t ECLIPSE_MAP_SIDE = 4;

typedef struct eclipse_t {
    timepoint_t time;       // UTC, to the second
    double julianDate = 0;  // UTC, as in the calendar
    uint8_t moon = 0;       // MOON_IO to MOON_CALLISTO
    bool reappears = false; // Comes back; otherwise goes out
    // The maps of the moons before and after: a bit for each place, the high bit the farthest east, four on either side
    // of the planet. They differ in the moon's own
    uint8_t before = 0;
    uint8_t after = 0;
} eclipse_t;

// "Io", "Europa", "Ganymede", "Callisto"; "?" for any other number
const char *jupiter_moon_name(uint8_t moon);

// Whether a record is one the calendar can hold: a moon of Jupiter's, and maps that differ in one place, the way its
// event says
bool eclipse_record_possible(const EclipseRecord &record);

/*
 * begin() and end() make a session of many reads, in which the copy read from stays open. Without one, each read
 * opens a copy and closes it again.
 */
class EclipseCalendar {
public:
    EclipseCalendar();

    void begin();
    void end();

    // The first eclipse at or after a Julian date, and the last before it. False when no copy spanning the date holds
    // one, or holds it sound
    bool next(double julianDate, eclipse_t *eclipse);
    bool previous(double julianDate, eclipse_t *eclipse);

    /*
     * Repairs a copy from the others, and the header copies of its set that are marked damaged (DataFile::repair). Where
     * the spans differ, as the flash set's does from the card's, an event is found by its date and given its place in
     * this copy's: from a copy whose span holds the start of this one's, so the flash's from the card's, not back
     */
    bool repair(uint8_t copy);
    bool repairHeaderCopies(uint8_t copy);

    // The span of the set of copy, from the first of its copies that checks out: false, and none, if none does
    bool span(uint8_t copy, uint32_t *julianStart, uint32_t *days);

    // How many eclipses the first copy of another set than that of copy holds of the days from julianStart; false if
    // none spans them
    bool countElsewhere(uint8_t copy, uint32_t julianStart, uint32_t days, uint32_t *count);

    // Gives the set of copy the days from julianStart, as SolarSystemEphemeris::respan does the planets'
    bool respan(uint8_t copy, uint32_t julianStart, uint16_t days);

private:
    DataFile<EclipsesHeader> file;
    EclipseRecord record;
    EclipseRecord searched;     // Read in finding a place, while record waits
    bool session = false;

    // Where the target's span begins in the source copy open, for repair
    int offsetCopy = -1;
    uint32_t offsetStart = 0;
    uint32_t offset = 0;

    uint32_t placeInOpenCopy(double julianDate);
    uint32_t translate(const EclipsesHeader &target, uint32_t index, const EclipsesHeader &source);
    bool spanningElsewhere(uint8_t copy, uint32_t julianStart, uint32_t days);
    bool take(RecordState found, eclipse_t *eclipse);
};

extern EclipseCalendar eclipseCalendar;

#endif //NAVIPUTER_ECLIPSE_CALENDAR_H
