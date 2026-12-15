#include "stars_ui.h"
#include <logging.h>
#include <observation_files.h>
#include <stars_calc.h>


bool ResetObservations::ask(char *text, const size_t size) {
    const uint32_t count = observationList.getObservationCount();
    snprintf(text, size, count == 0 ? "No observations" : "Reset %lu %s?\nTheir calculations\nare lost",
             (unsigned long) count, count == 1 ? "observation" : "observations");
    return count > 0;
}

void ResetObservations::act() {
    const uint32_t count = observationList.getObservationCount();
    uint32_t failed = 0;

    for (uint32_t number = 0; number < count; number++) {
        const bool wasReset = reset(number);
        failed += wasReset ? 0 : 1;
    }

    LOG_STATUS("%lu observations reset, %lu failed", (unsigned long) (count - failed), (unsigned long) failed);

    // The message is copied, so it may live here
    char message[48];
    snprintf(message, sizeof(message), "%lu observations reset\n%lu failed", (unsigned long) (count - failed),
             (unsigned long) failed);

    screen.message.show(parent, message);
}

bool ResetObservations::reset(const uint32_t number) {
    const bool fetched = observationList.getObservation(number, &observation);

    if (!fetched) {
        LOG_ERROR("ER0521", "Observation %lu could not be read for reset", (unsigned long) (number + 1));
        return false;
    }

    // Only what was entered is kept, the same way the wizard makes a new observation
    const auto entered = observation.step0;
    observation = observation_t{};

    step0_set_measurements(&observation, entered.body, entered.timepoint, entered.rawSight, entered.limb,
                           entered.indexCompensation, entered.heightOfEye);

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    if (observation.state != observation_t::COMPLETE) {
        // The stored observation is left as it was
        LOG_ERROR("ER0522", "Observation %lu could not be reduced on reset", (unsigned long) (number + 1));
        return false;
    }

    const bool stored = observationList.setObservation(number, &observation);

    if (!stored) {
        LOG_ERROR("ER0523", "Observation %lu could not be saved on reset", (unsigned long) (number + 1));
        return false;
    }

    return true;
}
