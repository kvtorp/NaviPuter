#include "stars_ui.h"
#include <observation_files.h>


// Intercepts and fixes are made from the observations, so they go too
bool clear_observation_lists() {
    const bool observationsCleared = observationList.clear();
    const bool interceptsCleared = interceptList.clear();
    const bool fixesCleared = fixList.clear();

    return observationsCleared && interceptsCleared && fixesCleared;
}

bool ClearObservations::ask(char *text, const size_t size) {
    const uint32_t count = observationList.getObservationCount();
    snprintf(text, size, count == 0 ? "No observations" : "Clear %lu\n%s?", (unsigned long) count,
             count == 1 ? "observation" : "observations");
    return count > 0;
}

void ClearObservations::act() {
    const bool cleared = clear_observation_lists();

    screen.message.show(parent, cleared ? "Observations cleared" : "Could not clear\nobservations");
}
