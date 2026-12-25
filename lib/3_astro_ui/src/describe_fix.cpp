#include "stars_ui.h"
#include <angles.h>
#include <headings.h>
#include <places.h>


void describe_fix(const fix_result_t &fix, char *text, const size_t size) {
    // The movements are not in the result log: from Plot they are 0, and left out
    if (fix.outcome != fix_result_t::CONVERGED && fix.lastMovement > 0) {
        snprintf(text, size, "NOT converging\nmoved %.1f, then %.1f nm\n%lu of %lu sights used\n"
                 "Last estimate, NOT a fix", fix.previousMovement, fix.lastMovement, (unsigned long) fix.usedCount,
                 (unsigned long) fix.sightCount);
        return;
    }

    if (fix.outcome != fix_result_t::CONVERGED) {
        snprintf(text, size, "NOT converging\n%lu of %lu sights used\nCEP50 %.1f CEP75 %.1f nm\n"
                 "Last estimate, NOT a fix", (unsigned long) fix.usedCount, (unsigned long) fix.sightCount, fix.cep50,
                 fix.cep75);
        return;
    }

    const char *label =
        fix.shape == fix_result_t::MOON_OFF ? "CHECK: time, Moon off" :
        fix.legendary ? "LEGENDARY" :
        fix.shape == fix_result_t::CONSISTENT ? "OK" :
        fix.shape == fix_result_t::HEAVY_TAIL ? "CHECK: heavy tail" : "TOO FEW to judge";

    snprintf(text, size, "Fix, %lu iterations\n%lu of %lu sights used\nCEP50 %.1f CEP75 %.1f nm\n%s",
             (unsigned long) fix.iterations, (unsigned long) fix.usedCount, (unsigned long) fix.sightCount,
             fix.cep50, fix.cep75, label);
}

void describe_moon(const fix_result_t &fix, char *text, const size_t size) {
    snprintf(text, size, "CHECK TIME AND DATE\nThe Moon is %.0f nm\noff the star fix. The\nsight may be right and\n"
             "the watch wrong", fabs(fix.moonOff));
}

void describe_run(const fix_result_t &fix, char *text, const size_t size) {
    if (fix.runSpeed == 0) {
        snprintf(text, size, "Stationary fix\nNo course and speed\nset, no run");
        return;
    }

    const timepoint_t &time = fix.fixTime;
    char course[24];
    format_heading(course, sizeof(course), fix.runCourse, places.origin());
    snprintf(text, size, "Running fix, for\n%04lu-%02lu-%02lu %02lu:%02lu:%02lu\nCourse %s\nSpeed %.1f kn\n"
             "Run %.1f nm", (unsigned long) time.year, (unsigned long) time.month, (unsigned long) time.day,
             (unsigned long) time.hour, (unsigned long) time.minute, (unsigned long) time.second, course,
             fix.runSpeed, fix.runDistance);
}

void describe_divergence(char *text, const size_t size) {
    snprintf(text, size, "The sights disagree:\nthe estimate moves\nmore each time round.\nSee Observations >\n"
             "Plot; retake or\nexclude the odd ones");
}

// A count line of a reason, left out when no pair had it
static size_t add_reason(char *text, const size_t size, const size_t length, const uint32_t pairs,
                         const char *reason) {
    if (pairs == 0 || length >= size) {
        return length;
    }

    const int written = snprintf(text + length, size - length, "\n%lu %s", (unsigned long) pairs, reason);
    return written > 0 ? std::min(size, length + (size_t) written) : length;
}

void describe_no_fix(const fix_result_t &fix, char *text, const size_t size) {
    if (fix.sightCount == 0) {
        snprintf(text, size, "No fix\nNo sights to use\n\nObservations > New");
        return;
    }

    if (fix.sightCount == 1) {
        snprintf(text, size, "No fix\n1 sight: a fix needs\ntwo or more, of\nbodies wide apart");
        return;
    }

    const int written = snprintf(text, size, "No fix, %lu sights\nNo pair cuts well:", (unsigned long) fix.sightCount);
    size_t length = written > 0 ? std::min(size, (size_t) written) : 0;
    length = add_reason(text, size, length, fix.pairsTooClose, "under 20° apart");
    length = add_reason(text, size, length, fix.pairsTouching, "circles only touch");
    length = add_reason(text, size, length, fix.pairsCuttingBadly, "cut under 20°");

    if (length < size) {
        snprintf(text + length, size - length, "\nBodies wide apart in\nazimuth cut well");
    }
}
