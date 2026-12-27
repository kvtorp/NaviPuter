//
// Time > Watch rate (the user, 2026-12-27; info/web-view.md): the watch's rate on the device itself, so that the
// navigator sees it without a laptop, as the web view's time log shows it (watch_rate_now)
//

#include "stars_ui.h"
#include <result_log.h>
#include <math.h>

// An error as the watch shows it: +14.2 s, -3 min 05 s, +1 h 02 min
static void error_text(char *out, const size_t size, const double seconds) {
    const char sign = seconds < 0 ? '-' : '+';
    const double whole = fabs(seconds);

    if (whole < 60) {
        snprintf(out, size, "%c%.1f s", sign, whole);
        return;
    }

    const unsigned long rounded = (unsigned long) lround(whole);

    if (rounded < 3600) {
        snprintf(out, size, "%c%lu min %02lu s", sign, rounded / 60, rounded % 60);
        return;
    }

    snprintf(out, size, "%c%lu h %02lu min", sign, rounded / 3600, (rounded % 3600) / 60);
}

void WatchRateView::enter() {
    uint32_t sights = 0;
    const watch_rate_t rate = watch_rate_now(&sights);
    char error[24];
    error_text(error, sizeof(error), rate.errorAtLast);
    const timepoint_t &last = rate.last;

    screen.clearScreen();

    if (rate.points == 0) {
        screen.printf("%lu time %s, none\nfound a time\n\nLunar distances find\nthe watch's error;\n"
                      "two an hour apart,\nits rate", (unsigned long) sights, sights == 1 ? "sight" : "sights");
        screen.update();
        return;
    }

    // Within an hour, the error is their mean, and how far they lie from it tells what the mean is worth
    if (!rate.rated) {
        char scatter[24] = "";
        error_text(scatter, sizeof(scatter), rate.rms);
        screen.printf("Watch %s\nat the last sight\n%04lu-%02lu-%02lu %02lu:%02lu\n%s%s\nNo rate: it needs\n"
                      "sights an hour apart", error, (unsigned long) last.year, (unsigned long) last.month,
                      (unsigned long) last.day, (unsigned long) last.hour, (unsigned long) last.minute,
                      rate.points > 1 ? "Scatter " : "", rate.points > 1 ? scatter + 1 : "");
        screen.update();
        return;
    }

    screen.printf("%s %.1f s a day\nWatch %s at\n%04lu-%02lu-%02lu %02lu:%02lu\n%u sights, %.1f days\n"
                  "Scatter %.0f s", rate.secondsPerDay >= 0 ? "Gains" : "Loses", fabs(rate.secondsPerDay), error,
                  (unsigned long) last.year, (unsigned long) last.month, (unsigned long) last.day,
                  (unsigned long) last.hour, (unsigned long) last.minute, (unsigned) rate.points, rate.spanDays,
                  rate.rms);
    screen.update();
}
