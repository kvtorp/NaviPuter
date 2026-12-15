#include "stars_ui.h"
#include <logging.h>
#include <persistence.h>
#include <places.h>
#include <stars_fix.h>


void CalculateIntercepts::enter() {
    screen.clearScreen();
    screen.println("Calculating...");
    screen.update();

    wrapCalculate();

    if (!fixFound) {
        screen.message.show(parent, resultMessage);
        return;
    }

    moonToShow = result.shape == fix_result_t::MOON_OFF;
    divergenceToShow = result.outcome == fix_result_t::DIVERGED;
    screen.message.show(this, resultMessage, result.position);
}

void CalculateIntercepts::resume() {
    if (divergenceToShow) {
        divergenceToShow = false;
        describe_divergence(resultMessage, sizeof(resultMessage));
        screen.message.show(this, resultMessage);
        return;
    }

    if (moonToShow) {
        moonToShow = false;
        describe_moon(result, resultMessage, sizeof(resultMessage));
        screen.message.show(this, resultMessage);
        return;
    }

    describe_run(result, resultMessage, sizeof(resultMessage));
    screen.message.show(parent, resultMessage);
}


void CalculateIntercepts::wrapCalculate() {
    fixFound = false;

    // A running fix needs both the course and a speed; without either, the fix is stationary
    const scalar_p course = Persistence.getCourse();
    const scalar_p speed = Persistence.getSpeed();
    const bool running = course.provenance != NOT_SET && speed.provenance != NOT_SET && speed.value > 0;

    const bool calculated = calculate_fix(Persistence.getShapeRatioThreshold(), running ? course.value : 0,
                                          running ? speed.value : 0, &result);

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

    if (result.outcome == fix_result_t::RUN_TOO_LONG) {
        snprintf(resultMessage, sizeof(resultMessage), "Running fix\nRun %.1f nm, over\nthe %.0f nm limit\nNo fix",
                 result.runDistance, FIX_MAX_RUN);
        return;
    }

    if (result.outcome == fix_result_t::NO_FIX) {
        describe_no_fix(result, resultMessage, sizeof(resultMessage));
        return;
    }

    describe_fix(result, resultMessage, sizeof(resultMessage));
    const size_t length = strlen(resultMessage);
    fixFound = true;

    // A converged fix is taken as provided: it takes precedence over any calculated value. FIX is set to it, and a
    // waypoint of its time set, for reference (places.h). The origin stays as it is: the navigator makes the fix the
    // origin, from Find
    const bool converged = result.outcome == fix_result_t::CONVERGED;
    const bool saved = places.recordFix(result.position, converged, result.fixTime);

    snprintf(resultMessage + length, sizeof(resultMessage) - length, "%s%s%s",
             converged ? "" : "\nKept as FIX, calculated",
             saved ? "" : "\nFix NOT saved",
             result.logged ? "" : "\nResult NOT logged");
}
