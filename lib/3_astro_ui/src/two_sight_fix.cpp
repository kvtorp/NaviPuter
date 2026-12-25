#include "stars_ui.h"
#include <ephemeris_files.h>
#include <observation_files.h>
#include <logging.h>
#include <stdio.h>
#include <string.h>

// Sights the fix can use: reduced, whatever the last calculation made of them; not excluded, not unfinished
static bool usable(const observation_t &observation) {
    return observation.state == observation_t::COMPLETE || observation.state == observation_t::INACCURATE ||
           observation.state == observation_t::SUSPECT;
}

bool TwoSightFix::wrapFindLatest(uint32_t *count) {
    const uint32_t observationCount = observationList.getObservationCount();
    *count = 0;

    for (uint32_t number = 0; number < observationCount; number++) {
        const bool fetched = observationList.getObservation(number, &observation);

        if (!fetched) {
            LOG_ERROR("ER0563", "Two-sight fix: observation %lu could not be read", (unsigned long) (number + 1));
            return false;
        }

        if (!usable(observation)) {
            continue;
        }

        // The first two kept; past them, a later sight takes the place of the earlier of the two
        const double time = observation.step0.timepoint.julianDate;
        const uint8_t at = *count < 2 ? (uint8_t) *count : times[0] < times[1] ? 0 : 1;
        const bool kept = *count < 2 || time > times[at];
        (*count)++;

        if (!kept) {
            continue;
        }

        numbers[at] = number;
        times[at] = time;

        const timepoint_t &when = observation.step0.timepoint;
        snprintf(lines[at], sizeof(lines[at]), "%.10s %02lu:%02lu", starNames.getName(observation.step0.body).buffer,
                 (unsigned long) when.hour, (unsigned long) when.minute);
    }

    return true;
}

void TwoSightFix::enter() {
    asked = false;
    uint32_t count = 0;

    observationList.begin();
    const bool found = wrapFindLatest(&count);
    observationList.end();

    if (!found) {
        screen.message.show(parent, "Observations could\nnot be read");
        return;
    }

    if (count < 2) {
        screen.message.show(parent, "Two-sight fix needs\ntwo sights\nObservations > New");
        return;
    }

    // The earlier first
    if (times[1] < times[0]) {
        const uint32_t number = numbers[0];
        numbers[0] = numbers[1];
        numbers[1] = number;
        const double time = times[0];
        times[0] = times[1];
        times[1] = time;
        char line[sizeof(lines[0])];
        memcpy(line, lines[0], sizeof(line));
        memcpy(lines[0], lines[1], sizeof(line));
        memcpy(lines[1], line, sizeof(line));
    }

    if (count > 2) {
        snprintf(contextText, sizeof(contextText), "The latest 2 of %lu\nFacing between them,", (unsigned long) count);
    } else {
        snprintf(contextText, sizeof(contextText), "Facing between them");
    }

    sideInput.context = contextText;
    sideInput.question = "On your left was";
    sideInput.choices = choices;
    sideInput.count = 2;
    asked = true;
    sideInput.open(this);
}

void TwoSightFix::resume() {
    if (!asked || !sideInput.set) {
        asked = false;
        leave();
        return;
    }

    asked = false;
    const uint32_t left = numbers[sideInput.chosen];
    const uint32_t right = numbers[1 - sideInput.chosen];

    LOG_STATUS("Two-sight fix: %s on the left, %s on the right", lines[sideInput.chosen], lines[1 - sideInput.chosen]);
    calculate.setHand(true, left, right);
    calculate.open(parent);
}
