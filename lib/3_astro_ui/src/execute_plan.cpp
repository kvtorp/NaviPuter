#include "stars_ui.h"
#include <angles.h>
#include <device_clock.h>
#include <logging.h>
#include <observation_files.h>
#include <observation_plan.h>
#include <persistence.h>


void ExecutePlan::enter() {
    deleteAsked = false;
    skyOpen = false;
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
    deleteInput.keepLabel = "Keep";
    deleteInput.goLabel = "Delete";
    deleteInput.open(this);
}

void ExecutePlan::resume() {
    // Back from the planisphere: done, Calculate; left before, the menu
    if (skyOpen) {
        skyOpen = false;

        if (sky.done()) {
            calculate.open(parent);
            return;
        }

        leave();
        return;
    }

    if (!deleteAsked) {
        ObservationWizard::resume();
        return;
    }

    deleteAsked = false;

    if (!deleteInput.set) {
        leave();
        return;
    }

    if (deleteInput.goAhead && !clear_observation_lists()) {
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

    // The planisphere where the navigator chose it and the plan has its time and place; the list otherwise, silently
    if (situation.known && Persistence.getPlanView() == PLAN_VIEW_PLANISPHERE) {
        skyOpen = true;
        sky.open(this);
        return;
    }

    askBody();
}

// The step line: where the body is in the plan, and where it will be seen, 20 characters at most
void ExecutePlan::askBody() {
    planned_body_t planned;
    const bool readable = wrapNextBody(&planned);
    observationPlan.end();

    if (!readable) {
        LOG_ERROR("ER0546", "The observation plan could not be read");
        screen.message.show(parent, "Plan could not\nbe read");
        return;
    }

    if (planned.body == SOLAR_INVALID) {
        LOG_STATUS("Plan executed: calculating");
        calculate.open(parent);
        return;
    }

    if (planned.placed) {
        snprintf(stepText, sizeof(stepText), "%lu/%lu Alt %.0f Az %.0f\n", (unsigned long) next, (unsigned long) count,
                 rad2deg(planned.altitude), whole_azimuth(planned.azimuth));
    } else {
        snprintf(stepText, sizeof(stepText), "Plan %lu/%lu, X skips\n", (unsigned long) next, (unsigned long) count);
    }

    bodyTaken(planned.body);
}

bool ExecutePlan::wrapNextBody(planned_body_t *planned) {
    *planned = planned_body_t();

    const bool opened = observationPlan.begin();

    if (!opened) {
        return false;
    }

    count = observationPlan.count();

    while (next < count) {
        const bool read = observationPlan.get(next, planned);
        next++;

        if (read) {
            return true;
        }

        LOG_ERROR("ER0547", "Planned body %lu could not be read: skipped", (unsigned long) next);
    }

    // After the last: a body that could not be read may have left something behind
    *planned = planned_body_t();
    return true;
}
