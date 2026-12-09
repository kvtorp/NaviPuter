#include "stars_ui.h"
#include <observation_files.h>


// Intercepts and fixes are made from the observations, so they go too
bool clear_observation_lists() {
    const bool observationsCleared = observationList.clear();
    const bool interceptsCleared = interceptList.clear();
    const bool fixesCleared = fixList.clear();

    return observationsCleared && interceptsCleared && fixesCleared;
}

void ClearObservations::enter() {
    const bool cleared = clear_observation_lists();

    screen.message.show(parent, cleared ? "Observations cleared" : "Could not clear\nobservations");
}
