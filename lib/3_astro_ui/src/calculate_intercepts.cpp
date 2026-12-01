#include "stars_ui.h"
#include <logging.h>
#include <persistence.h>
#include <stars_fix.h>


void CalculateIntercepts::enter() {
    screen.clearScreen();
    screen.canvas->println("Calculating...");
    screen.update();

    wrapCalculate();

    if (!originSet) {
        screen.message.show(parent, resultMessage);
        return;
    }

    const position_p origin = Persistence.getOrigin();
    screen.message.show(parent, resultMessage, origin.position);
}


void CalculateIntercepts::wrapCalculate() {
    fix_result_t result;

    originSet = false;

    const bool calculated = calculate_fix(Persistence.getShapeRatioThreshold(), &result);

    if (!calculated && result.sightCount > FIX_MAX_SIGHTS) {
        snprintf(resultMessage, sizeof(resultMessage), "Too many sights\n%lu, at most %lu",
                 (unsigned long) result.sightCount, (unsigned long) FIX_MAX_SIGHTS);
        return;
    }

    if (!calculated) {
        LOG_ERROR("ER0517", "Fix could not be calculated");
        snprintf(resultMessage, sizeof(resultMessage), "Calculation failed\nDetails on Serial");
        return;
    }

    if (result.outcome == fix_result_t::NO_FIX) {
        snprintf(resultMessage, sizeof(resultMessage), "%lu sights\nNo intercepts\nOrigin not set",
                 (unsigned long) result.sightCount);
        return;
    }

    describe_fix(result, resultMessage, sizeof(resultMessage));
    const size_t length = strlen(resultMessage);
    originSet = true;

    // A converged fix is taken as provided: it takes precedence over any calculated value
    const bool converged = result.outcome == fix_result_t::CONVERGED;
    Persistence.setOriginLocation(result.position.location, converged ? PROVIDED : CALCULATED);
    const bool saved = save_persistence();

    snprintf(resultMessage + length, sizeof(resultMessage) - length, "%s%s%s",
             converged ? "" : "\nOrigin calculated",
             saved ? "" : "\nOrigin not saved",
             result.logged ? "" : "\nResult not logged");
}
