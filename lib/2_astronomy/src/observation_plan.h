//
// The observation plan (NaviFication formats/observation_plan.toml): the bodies the navigator means to observe, in
// order, and the date, time and position they are planned for, whole or not at all. One file, disposable: on the card,
// in the flash only without it; a new plan replaces the old. With the situation, each body's altitude and azimuth there
// and then are kept with it.
//

#ifndef NAVIPUTER_OBSERVATION_PLAN_H
#define NAVIPUTER_OBSERVATION_PLAN_H

#include <stars_types.h>
#include <file_formats.h>

// The plan of the navigator's set, or the self test's (working_path)
static constexpr working_path_t OBSERVATION_PLAN = { "/sd/navi/plan.bin", "/sd/navi/test/plan.bin" };

typedef ObservationPlanHeaderLayout ObservationPlanHeader;
typedef ObservationPlanRecordLayout ObservationPlanRecord;

/*
 * The plan, opened for each use: begin, the calls, end. Each body is written line first, header second, so that a write
 * cut short leaves the header behind its lines, never ahead
 */
class ObservationPlan {
public:
    // A new plan, empty, for the situation, replacing the old one; left open
    bool create(const plan_situation_t &situation);

    /*
     * Opens the plan; false if there is none. A header not sound is read again, the file opened anew; not sound then
     * either, the plan is deleted, as it is of no use unread and a new one can be made
     */
    bool begin();

    // Whether there is a plan file, sound or not
    bool exists() const;
    void end();

    const plan_situation_t &situation() const {
        return planned;
    }

    uint32_t count() const;

    // The body at an index, as planned; false if it is not sound or beyond the plan
    bool get(uint32_t index, planned_body_t *body);

    /*
     * Adds a body to the end of the plan: with the situation, placed there and then for the height of eye, in meters.
     * added: as written. False if it could not be written; a body that could not be placed is written unplaced
     */
    bool add(uint8_t body, double heightOfEye, planned_body_t *added);

    /*
     * Takes every entry of a body out of the plan, the ones after moving up, each given its new place. False if a line
     * could not be read or written. The lines are moved first, the header last: a write cut short leaves a body twice,
     * never a line beyond the header
     */
    bool remove(uint8_t body);

    // Deletes the plan
    bool clear();

private:
    own_file_t file;
    ObservationPlanHeader header;
    ObservationPlanRecord record;
    plan_situation_t planned;
    bool open = false;

    bool saveHeader();
    bool openSound(const char *path);
    void readSituation();
};

/*
 * Where a body will be seen from the situation's position at its time, for a height of eye in meters: the altitude
 * the sextant reads, or the geometric one below the horizon, and the azimuth. False if the almanac could not be made,
 * as for a time outside the data; the body is then not placed
 */
bool place_planned_body(const plan_situation_t &situation, uint8_t body, double heightOfEye, planned_body_t *placed);

// The most bodies there can be: every star number, and the solar system's
constexpr uint32_t SKY_MAX_BODIES = STAR_BIT - 1 + SOLAR_BODY_COUNT;

/*
 * The bodies above the sea horizon from the situation's position at its time, for a height of eye in meters: every
 * star of the catalogue, and the Sun, the Moon and the planets, each placed as for the plan, kept if its sextant
 * altitude is 0 or more, sorted by azimuth from north through east. At most capacity are given; the number given is
 * returned, 0 without the situation. A body that cannot be placed is left out. kept, if given, is called with each
 * body as it is kept, before the next is placed, so that it can be shown at once
 */
typedef void (*sky_body_kept)(const planned_body_t &body, void *context);

uint32_t list_bodies_above_horizon(const plan_situation_t &situation, double heightOfEye, planned_body_t *bodies,
                                   uint32_t capacity, sky_body_kept kept = nullptr, void *context = nullptr);

/*
 * A direction among the stars as seen from the situation's position at its time: right ascension and declination in
 * degrees, J2000, to the geometric altitude and the azimuth in radians. For a background, such as the asterisms: in
 * floats, without precession, refraction or dip, each well under a degree. The frame is made once for many directions
 */
typedef struct sky_orientation_t {
    float sinLatitude;
    float cosLatitude;
    float sinSidereal;          // Of the local mean sidereal time, the meridian's right ascension
    float cosSidereal;
} sky_orientation_t;

// False without the situation
bool make_sky_orientation(const plan_situation_t &situation, sky_orientation_t *frame);

void sky_direction(const sky_orientation_t &frame, float rightAscension, float declination, float *altitude, float *azimuth);

/*
 * The asterisms (asterisms_data.h, from NaviFication/decisions/asterisms.toml) as seen from the situation: each line
 * between its two stars cut into pieces of at most ASTERISM_PIECE along the great circle, and every piece with both
 * ends above the
 * horizon given to piece, by the altitude and azimuth of its ends, radians. A line that crosses the horizon stops
 * short of it, by at most a piece. Nothing without the situation
 */
constexpr float ASTERISM_PIECE = 3.0f;      // Degrees

typedef void (*sky_piece_t)(float altitude1, float azimuth1, float altitude2, float azimuth2, void *context);

void trace_asterisms(const plan_situation_t &situation, sky_piece_t piece, void *context);

/*
 * The asterisms among the stars, without a place or a time: each line given whole, with its asterism, by the stars at
 * its ends, as unit vectors, x towards the equinox, z towards the pole, J2000. For a chart of the sky itself, which
 * draws them straight
 */
typedef void (*star_piece_t)(uint16_t asterism, const float from[3], const float to[3], void *context);

void trace_asterism_lines(star_piece_t piece, void *context);

// The asterisms: how many, and each one's name, UTF-8
uint16_t asterism_count();
const char *asterism_name(uint16_t asterism);

extern ObservationPlan observationPlan;

#endif //NAVIPUTER_OBSERVATION_PLAN_H
