//
// The time from a lunar distance: the sextant's angle between the Moon's bright limb and a star, a planet or the Sun's
// near limb, which changes by about the Moon's own diameter an hour. info/timekeeping.md, "Lunar distances"
//

#ifndef NAVIPUTER_LUNAR_DISTANCE_H
#define NAVIPUTER_LUNAR_DISTANCE_H

#include <stars_types.h>
#include <records.h>
#include <file_formats.h>

/*
 * The device predicts what the sextant reads, rather than clearing the reading as the tables had to: both bodies are
 * placed as seen from the position, parallax, aberration and refraction in, and the distance is taken between the
 * refracted outlines. The Moon's outline is its topocentric disc, each point of it refracted at its own altitude, so
 * the flattening of a low Moon comes out by itself; the Sun's likewise. A star is a point, a planet its centre.
 *
 * The limb is the device's to say, not the navigator's to choose: only the bright limb can be measured, and the lit
 * part of the Moon's outline is always a half circle, centred where the Sun is seen from the Moon. The star touches
 * the outline where the great circle from the Moon's centre to it crosses it: the near side if that is lit, else the
 * far side, which then is. Where it crosses close to a horn, the cusp, the contact is poorly defined: hornMargin says
 * how far from the nearer horn it is, 90° at the middle of the bright limb. A star far off the Moon's path, the
 * ecliptic more or less, has its contact near a horn, as the Sun is near the ecliptic too.
 */
typedef struct lunar_distance_t {
    double distance = 0;        // Radians: from the body, or the Sun's near limb, to the Moon's bright limb, apparent
    double centreDistance = 0;  // Radians, between the apparent centres, refracted
    bool farLimb = false;       // The bright limb faces away from the body, and the star is brought across the disc
    double hornMargin = 0;      // Radians, of the contact from the nearer horn
    double moonAltitude = 0;    // Apparent, of the centre
    double bodyAltitude = 0;
    double moonRadius = 0;      // Topocentric, unrefracted
    double clock = 0;           // Radians, 0 to 2 pi: where the body is from the Moon (sky_clock_angle)
} lunar_distance_t;

/*
 * Where a body is from the centre, as a clock's hand points, facing the centre: 12 o'clock towards the zenith, along
 * the centre's vertical, 3 o'clock to the right, 6 towards the horizon. The way to turn the sextant about its line of
 * sight, the Moon held in view as the horizon is, to bring the body in. Radians, clockwise from up, 0 to 2 pi; 0 at
 * the zenith, where up is not defined. Unit vectors in the horizon: east, north, up
 */
double sky_clock_angle(const Vector3D &centre, const Vector3D &body);

// The angle on the clock's face, the hour nearest: 1 to 12
uint8_t clock_hour(double clock);

// Which limb is taken: the bright one, as found, or one held, as while the time is solved for
typedef enum : uint8_t { LUNAR_LIMB_BRIGHT, LUNAR_LIMB_NEAR, LUNAR_LIMB_FAR } lunar_limb_t;

// The lowest a body is taken at, apparent: below it the refraction, and so the distance, is not known well enough
constexpr double LUNAR_LOWEST_ALTITUDE = 5 * M_PI / 180;

/*
 * The distance the sextant reads, without index error, between the Moon and body at a Julian date (UTC), from an
 * earth-fixed location at sea level. False if a body could not be placed, as outside the data, if either is below
 * LUNAR_LOWEST_ALTITUDE, or at a pole; the distance is then not set
 */
bool lunar_distance_at(uint8_t body, double julianDate, const Vector3D &location, lunar_limb_t limb,
                       lunar_distance_t *distance);

// The time a lunar distance gives, and what it is worth
typedef struct lunar_time_t {
    enum : uint8_t {
        FOUND,
        NOT_PLACED,     // A body not placed at the watch time, or on the way: outside the data, or too low
        TOO_SLOW,       // The distance changes too slowly for a time worth having: the body is across the Moon's path
        NOT_FOUND,      // No time within LUNAR_SEARCH_SECONDS of the watch's: the distance or the watch is far off
        SAME_BODY       // The Moon to itself
    } outcome = NOT_PLACED;
    double julianDate = 0;      // The time found, UTC, to the second
    lunar_distance_t at;        // The distance at the time found, its limb and margin
    double rate = 0;            // Radians a second, of the distance, signed: growing positive
    double positionSeconds = 0; // How far the time moves for a position 10 nm off, the worst way, seconds
} lunar_time_t;

// The distance must change by at least this, radians a second (10' an hour): 0.1' is then worth at most 36 s
constexpr double LUNAR_SLOWEST_RATE = 10.0 / 60 * M_PI / 180 / 3600;

// The farthest the time found may lie from the watch's, seconds
constexpr double LUNAR_SEARCH_SECONDS = 6 * 3600;

/*
 * The time at which the distance between the Moon and body, as the sextant reads it, is measured (radians, index error
 * taken off), seen from a position at sea level; the watch's time, a Julian date, to start from. The limb is the bright
 * one at the watch's time, held while solving. Returns whether a time was found: result's outcome says why not
 */
bool lunar_time(uint8_t body, double measured, double watchJulianDate, const position_coords &position,
                lunar_time_t *result);

// A body worth a lunar distance now
typedef struct lunar_pair_t {
    uint8_t body = SOLAR_INVALID;
    lunar_distance_t at;
    double rate = 0;            // Radians a second, signed
} lunar_pair_t;

// Of a good pair: the distance from 20° to 110°, both bodies above 10°, the contact at least 30° from a horn
constexpr double LUNAR_PAIR_NEAREST = 20 * M_PI / 180;
constexpr double LUNAR_PAIR_FARTHEST = 110 * M_PI / 180;
constexpr double LUNAR_PAIR_LOWEST = 10 * M_PI / 180;
constexpr double LUNAR_PAIR_HORN_MARGIN = 30 * M_PI / 180;

/*
 * The bodies of good pairs with the Moon at a Julian date from a position: the stars of the catalogue, the planets and
 * the Sun, the fastest first, as the time is best found from them. At most capacity are given; the number given is
 * returned, 0 if the Moon is not up. kept, if given, is called each time a pair is kept, with the pairs as they stand,
 * so that they can be shown as they are found
 */
typedef void (*lunar_pairs_kept)(const lunar_pair_t *pairs, uint32_t count, void *context);

uint32_t list_lunar_pairs(double julianDate, const position_coords &position, lunar_pair_t *pairs, uint32_t capacity,
                          lunar_pairs_kept kept = nullptr, void *context = nullptr);


/*
 * The lunar plan (NaviFication formats/lunar_plan.toml): the bodies the navigator means to take lunar distances to, in
 * order, with the time and place planned for, always both. One file, disposable: on the card, in the flash only
 * without it; a new plan replaces the old. Each pair keeps what was found of it then. Opened for each use: begin, the
 * calls, end; each pair written line first, header second, as the observation plan is
 */
static constexpr working_path_t LUNAR_PLAN = { "/sd/navi/lunar-plan.bin", "/sd/navi/test/lunar-plan.bin" };

typedef LunarPlanHeaderLayout LunarPlanHeader;
typedef LunarPlanRecordLayout LunarPlanRecord;

class LunarPlan {
public:
    // A new plan, empty, for the situation, which must be known, replacing the old one; left open
    bool create(const plan_situation_t &situation);

    // Opens the plan; false if there is none. A header not sound is read again, then the plan deleted
    bool begin();
    void end();

    const plan_situation_t &situation() const {
        return planned;
    }

    uint32_t count() const;

    // The pair at an index, as planned; false if it is not sound or beyond the plan
    bool get(uint32_t index, lunar_pair_t *pair);

    // Whether a body is in the plan, the plan open
    bool holds(uint8_t body);

    // Adds a pair to the end of the plan; false if it could not be written
    bool add(const lunar_pair_t &pair);

    // Takes a body out, the pairs after moving up; false if a line could not be read or written
    bool remove(uint8_t body);

    bool clear();

private:
    own_file_t file;
    LunarPlanHeader header;
    LunarPlanRecord record;
    plan_situation_t planned;
    bool open = false;

    bool saveHeader();
    bool openSound(const char *path);
    void readSituation();
};

extern LunarPlan lunarPlan;

#endif //NAVIPUTER_LUNAR_DISTANCE_H
