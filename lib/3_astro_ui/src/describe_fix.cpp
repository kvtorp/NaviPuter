#include "stars_ui.h"
#include <angles.h>


void describe_fix(const fix_result_t &fix, char *text, const size_t size) {
    if (fix.outcome != fix_result_t::CONVERGED) {
        snprintf(text, size, "Not converging\n%lu of %lu sights used\nCEP50 %.1f CEP75 %.1f nm",
                 (unsigned long) fix.usedCount, (unsigned long) fix.sightCount, fix.cep50, fix.cep75);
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
    format_bearing(course, sizeof(course), fix.runCourse);
    snprintf(text, size, "Running fix, for\n%04lu-%02lu-%02lu %02lu:%02lu:%02lu\nCourse %s\nSpeed %.1f kn\n"
             "Run %.1f nm", (unsigned long) time.year, (unsigned long) time.month, (unsigned long) time.day,
             (unsigned long) time.hour, (unsigned long) time.minute, (unsigned long) time.second, course,
             fix.runSpeed, fix.runDistance);
}
