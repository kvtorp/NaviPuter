#include "stars_ui.h"
#include <device_clock.h>
#include <logging.h>
#include <observation_files.h>
#include <observation_plan.h>


void ExecutePlan::enter() {
    deleteAsked = false;
    next = 0;
    stepText[0] = '\0';

    const bool opened = observationPlan.begin();
    count = opened ? observationPlan.count() : 0;
    observationPlan.end();

    if (!opened) {
        screen.message.show(parent, "No plan\nMake one in New");
        return;
    }

    if (count == 0) {
        screen.message.show(parent, "The plan has\nno bodies");
        return;
    }

    limbInput.skippable = true;
    timeInput.skippable = true;
    altitudeInput.skippable = true;

    const uint32_t existing = observationList.getObservationCount();

    if (existing == 0) {
        begin();
        return;
    }

    deleteAsked = true;
    snprintf(deleteText, sizeof(deleteText), "%lu %s\nin the list\n\nDelete them first?", (unsigned long) existing,
             existing == 1 ? "observation" : "observations");
    deleteInput.question = deleteText;
    deleteInput.open(this);
}

void ExecutePlan::resume() {
    if (!deleteAsked) {
        ObservationWizard::resume();
        return;
    }

    deleteAsked = false;

    if (!deleteInput.set) {
        leave();
        return;
    }

    if (deleteInput.yes && !clear_observation_lists()) {
        LOG_ERROR("ER0545", "Observations could not be cleared before the plan");
        screen.message.show(parent, "Could not clear\nobservations");
        return;
    }

    begin();
}

void ExecutePlan::begin() {
    const bool opened = observationPlan.begin();
    const plan_situation_t situation = opened ? observationPlan.situation() : plan_situation_t();
    observationPlan.end();

    if (situation.known) {
        set_now(situation.time);
        LOG_STATUS("Device time set to the plan's: %04lu-%02lu-%02lu %02lu:%02lu:%02lu",
                   (unsigned long) situation.time.year, (unsigned long) situation.time.month,
                   (unsigned long) situation.time.day, (unsigned long) situation.time.hour,
                   (unsigned long) situation.time.minute, (unsigned long) situation.time.second);
    }

    askBody();
}

void ExecutePlan::askBody() {
    uint8_t body = SOLAR_INVALID;
    const bool readable = wrapNextBody(&body);
    observationPlan.end();

    if (!readable) {
        LOG_ERROR("ER0546", "The observation plan could not be read");
        screen.message.show(parent, "Plan could not\nbe read");
        return;
    }

    if (body == SOLAR_INVALID) {
        LOG_STATUS("Plan executed: calculating");
        calculate.open(parent);
        return;
    }

    snprintf(stepText, sizeof(stepText), "Plan %lu/%lu, X skips\n", (unsigned long) next, (unsigned long) count);
    bodyTaken(body);
}

bool ExecutePlan::wrapNextBody(uint8_t *body) {
    *body = SOLAR_INVALID;

    const bool opened = observationPlan.begin();

    if (!opened) {
        return false;
    }

    count = observationPlan.count();
    planned_body_t planned;

    while (next < count) {
        const bool read = observationPlan.get(next, &planned);
        next++;

        if (read) {
            *body = planned.body;
            return true;
        }

        LOG_ERROR("ER0547", "Planned body %lu could not be read: skipped", (unsigned long) next);
    }

    return true;
}
