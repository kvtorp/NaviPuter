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
