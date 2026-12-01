#include "stars_ui.h"


void describe_fix(const fix_result_t &fix, char *text, const size_t size) {
    if (fix.outcome != fix_result_t::CONVERGED) {
        snprintf(text, size, "Not converging\n%lu of %lu sights used\nCEP50 %.1f CEP75 %.1f nm",
                 (unsigned long) fix.usedCount, (unsigned long) fix.sightCount, fix.cep50, fix.cep75);
        return;
    }

    const char *label =
        fix.legendary ? "LEGENDARY" :
        fix.shape == fix_result_t::CONSISTENT ? "OK" :
        fix.shape == fix_result_t::HEAVY_TAIL ? "CHECK: heavy tail" : "TOO FEW to judge";

    snprintf(text, size, "Fix, %lu iterations\n%lu of %lu sights used\nCEP50 %.1f CEP75 %.1f nm\n%s",
             (unsigned long) fix.iterations, (unsigned long) fix.usedCount, (unsigned long) fix.sightCount,
             fix.cep50, fix.cep75, label);
}

void describe_run(const fix_result_t &fix, char *text, const size_t size) {
    if (fix.runSpeed == 0) {
        snprintf(text, size, "Stationary fix\nNo course and speed\nset, no run");
        return;
    }

    const timepoint_t &time = fix.fixTime;
    snprintf(text, size, "Running fix, for\n%04lu-%02lu-%02lu %02lu:%02lu:%02lu\nCourse %.1f°\nSpeed %.1f kn\n"
             "Run %.1f nm", (unsigned long) time.year, (unsigned long) time.month, (unsigned long) time.day,
             (unsigned long) time.hour, (unsigned long) time.minute, (unsigned long) time.second, fix.runCourse,
             fix.runSpeed, fix.runDistance);
}
