#include "stars_ui.h"
#include <logging.h>
#include <observation_files.h>


void ExcludeObservationDetail::setObservation(const uint32_t n, observation_t *shown) {
    ObservationDetail::setObservation(n, shown);
    excluded = shown;
}

const char *ExcludeObservationDetail::prompt() const {
    return "1: Back  0: Exclude";
}

void ExcludeObservationDetail::act() {
    screen.message.show(parent, wrapExclude());
}

// Only the state changes: the entered values and the reduction stay, for inspection
const char *ExcludeObservationDetail::wrapExclude() {
    excluded->state = observation_t::EXCLUDED;
    const bool stored = observationList.setObservation(number, excluded);

    if (!stored) {
        LOG_ERROR("ER0529", "Observation %lu could not be saved as excluded", (unsigned long) (number + 1));
        return "Could not exclude\nobservation";
    }

    LOG_STATUS("Observation %lu excluded", (unsigned long) (number + 1));

    return "Observation excluded\nReset brings it back";
}
