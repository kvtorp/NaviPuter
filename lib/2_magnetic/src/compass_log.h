//
// The compass log (NaviFication formats/compass_log.toml, info/magnetic.md): what the boat's steering compass has been
// compared with, each observation a compass heading and the bearing it is checked against. The deviation curve is fitted
// to the observations in use (deviation.h); it is derived, and never kept. High loss: on the card and in the flash,
// merged as the waypoints are when the card is of another device.
//

#ifndef NAVIPUTER_COMPASS_LOG_H
#define NAVIPUTER_COMPASS_LOG_H
#include <basic_types.h>
#include <file_formats.h>
#include <records.h>

typedef CompassLogHeaderLayout CompassLogHeader;
typedef CompassLogRecordLayout CompassRecord;

static constexpr working_path_t COMPASS_LOG = { "/sd/navi/compass.bin", "/sd/navi/test/compass.bin" };

typedef enum : uint8_t {
    COMPASS_CARD = 1,       // a deviation card's entry: the reference magnetic, no variation
    COMPASS_BODY = 2        // a body steered towards: the reference its true azimuth, with the variation then
} compass_kind_t;

// The body of an observation that has none, as the device numbers bodies
constexpr uint8_t COMPASS_NO_BODY = 255;

typedef struct compass_identity_t {
    uint64_t device = 0;
    uint32_t boot = 0;
    uint16_t sequence = 0;
} compass_identity_t;

typedef struct compass_observation_t {
    uint32_t slot = 0;
    compass_identity_t creator = {};
    uint32_t version = 0;
    compass_kind_t kind = COMPASS_CARD;
    bool used = true;
    double compass = 0;         // degrees, the compass heading as read
    double reference = 0;       // degrees, the bearing it is checked against: magnetic for a card, true for a body
    double variation = 0;       // degrees, east positive, between the reference and magnetic
    uint8_t body = COMPASS_NO_BODY;
    double julianDate = 0;      // UTC; 0 for a card's entry
    double latitude = 0;        // degrees, geodetic; 0 for a card's entry
    double longitude = 0;
} compass_observation_t;

// The deviation an observation shows, east positive, between -180 and 180: reference - compass - variation
double observation_deviation(const compass_observation_t &observation);

/*
 * A body steered towards (todo 3.3): the body's true azimuth at the time and place, for a height of eye in meters, and
 * the variation there then, with the compass heading read, as an observation to add. False if the body cannot be placed
 * or the model gives no variation; caution, if given, says the place is in NOAA's zones, where a compass is weak
 */
bool body_observation(uint8_t body, const timepoint_t &time, const position_coords &place, double heightOfEye,
                      double compass, compass_observation_t *observation, bool *caution = nullptr);

// Raised at every change of any compass log, so that what is derived from it, the curve, knows to be made again
uint32_t compass_log_changes();

class CompassLog {
public:
    /*
     * The log at paths. The device's own (open_own_file): on the card and in the flash, every write to both. Otherwise
     * the one file at its path, a copy on one medium alone, for a merge
     */
    explicit CompassLog(const working_path_t &paths, const bool own = true) : paths(paths), own(own) { }

    // Opens the log, made empty if it is not there. False if it cannot be opened, or its header is not sound: the file
    // check sees to that
    bool begin();
    void end();

    const char *path() const {
        return working_path(paths);
    }

    uint32_t count() const;

    // The observation in a slot; false if it is not sound or beyond the log
    bool get(uint32_t slot, compass_observation_t *observation);

    // An observation made here, at the end: its slot, creator and version given here, and written back
    bool add(compass_observation_t *observation);

    // In the curve or left out: its version raised
    bool setUsed(uint32_t slot, bool used);

    // Taken out, the ones after it moved down a slot each, every one given its new place (law 3)
    bool remove(uint32_t slot);

    // Every observation taken out: the log made empty
    bool clear();

    /*
     * For a merge: an observation of another log as it is, its creator and version kept. Added at the end when no
     * observation here has its creator; over the one that has, when its version is higher; else nothing
     */
    bool take(const compass_observation_t &observation, bool *added, bool *updated);

private:
    const working_path_t paths;
    const bool own;
    own_file_t file;
    CompassLogHeader header;
    CompassRecord record;
    bool open = false;

    bool startEmpty();
    bool saveHeader();
    bool saveObservation(const compass_observation_t &observation);
};

/*
 * Merges the observations of from into into, both open, as the waypoints are merged: only adding and updating, never
 * taking out. Counted into added and updated. False if one could not be read or written
 */
bool merge_compass_logs(CompassLog &from, CompassLog &into, uint32_t *added, uint32_t *updated);

extern CompassLog compassLog;

#endif //NAVIPUTER_COMPASS_LOG_H
