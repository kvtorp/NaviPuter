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

    // Opens the plan; false if there is none, or its header is not sound
    bool begin();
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

    // Deletes the plan
    bool clear();

private:
    own_file_t file;
    ObservationPlanHeader header;
    ObservationPlanRecord record;
    plan_situation_t planned;
    bool open = false;

    bool saveHeader();
    void readSituation();
};

/*
 * Where a body will be seen from the situation's position at its time, for a height of eye in meters: the altitude
 * the sextant reads, or the geometric one below the horizon, and the azimuth. False if the almanac could not be made,
 * as for a time outside the data; the body is then not placed
 */
bool place_planned_body(const plan_situation_t &situation, uint8_t body, double heightOfEye, planned_body_t *placed);

extern ObservationPlan observationPlan;

#endif //NAVIPUTER_OBSERVATION_PLAN_H
