#include "stars_ui.h"
#include <observation_files.h>


void ClearObservations::enter() {
    // Intercepts and fixes are made from the observations, so they go too
    const bool observationsCleared = observationList.clear();
    const bool interceptsCleared = interceptList.clear();
    const bool fixesCleared = fixList.clear();

    const char *message = observationsCleared && interceptsCleared && fixesCleared
                              ? "Observations cleared"
                              : "Could not clear\nobservations";

    screen.message.show(parent, message);
}
