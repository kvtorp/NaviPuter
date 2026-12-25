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
    keepToAsk = divergenceToShow;
    offering = false;
    asking = false;
    screen.message.show(this, resultMessage, result.position);
}

// The choice after a fix not converging: 1 leaves FIX as it is, the common choice; 2 goes on to the question
static const char *const KEEP_CHOICES[] = { "Leave FIX as it is", "Take it as FIX" };

void CalculateIntercepts::resume() {
    if (offering) {
        offering = false;

        if (!keepChoice.set || keepChoice.chosen == 0) {
            screen.message.show(this, "Not kept: FIX is as\nit was");
            return;
        }

        asking = true;
        keepQuestion.question = "Take the estimate\nas FIX?\nIt is NOT a fix";
        keepQuestion.keepLabel = "Leave";
        keepQuestion.goLabel = "Take";
        keepQuestion.open(this);
        return;
    }

    if (asking) {
        asking = false;
        keepEstimate();
        return;
    }

    if (divergenceToShow) {
        divergenceToShow = false;
        describe_divergence(resultMessage, sizeof(resultMessage));
        screen.message.show(this, resultMessage);
        return;
    }

    // The estimate is NOT a fix, but when it is the only position there is, the navigator may want it anyway
    if (keepToAsk) {
        keepToAsk = false;
        offering = true;
        keepChoice.context = "The estimate is\nNOT a fix";
        keepChoice.question = "";
        keepChoice.choices = KEEP_CHOICES;
        keepChoice.count = 2;
        keepChoice.open(this);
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

void CalculateIntercepts::keepEstimate() {
    if (!keepQuestion.set || !keepQuestion.goAhead) {
        screen.message.show(this, "Not kept: FIX is as\nit was");
        return;
    }

    const bool saved = places.recordFix(result.position, false, result.fixTime);

    if (!saved) {
        LOG_ERROR("ER0556", "The diverged estimate could not be kept as FIX");
        screen.message.show(this, "Estimate NOT saved\nas FIX");
        return;
    }

    screen.message.show(this, "Kept as FIX,\ncalculated");
}


void CalculateIntercepts::setHand(const bool given, const uint32_t left, const uint32_t right) {
    handGiven = given;
    leftSight = left;
    rightSight = right;
}

void CalculateIntercepts::wrapCalculate() {
    fixFound = false;

    // A running fix needs both the course and a speed; without either, the fix is stationary
    const scalar_p course = Persistence.getCourse();
    const scalar_p speed = Persistence.getSpeed();
    const bool running = course.provenance != NOT_SET && speed.provenance != NOT_SET && speed.value > 0;

    const double runCourse = running ? course.value : 0;
    const double runSpeed = running ? speed.value : 0;
    const double threshold = Persistence.getShapeRatioThreshold();
    const bool calculated = handGiven
                                ? calculate_two_sight_fix(leftSight, rightSight, threshold, runCourse, runSpeed, &result)
                                : calculate_fix(threshold, runCourse, runSpeed, &result);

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
    // origin, from Find. An estimate not converging is kept only if the navigator says so (keepEstimate)
    const bool converged = result.outcome == fix_result_t::CONVERGED;
    const bool saved = !converged || places.recordFix(result.position, true, result.fixTime);

    snprintf(resultMessage + length, sizeof(resultMessage) - length, "%s%s",
             saved ? "" : "\nFix NOT saved",
             result.logged ? "" : "\nResult NOT logged");
}
