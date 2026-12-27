//
// The watch's rate (timekeeping.md): its error at each time a lunar distance found, against that time, fitted by least
// squares. Shown on the device under Time > Watch rate, and in the web view's time log (todo 4.1)
//

#include "result_log.h"
#include <stars_calc.h>
#include <records.h>
#include <logging.h>
#include <math.h>
#include <string.h>

/*
 * The watch's error at each time found, seconds the watch was ahead, against the time found, as a straight line by
 * least squares: the rate in seconds a day and the error at the last time. One point gives the error alone; none,
 * nothing. Times in days from the first, so that the Julian dates' size costs no precision
 */
watch_rate_t fit_watch_rate(const double *julianDates, const double *errors, const size_t count) {
    watch_rate_t fit;
    fit.points = count;

    if (count == 0) {
        return fit;
    }

    const double first = julianDates[0];
    double sumX = 0;
    double sumY = 0;

    for (size_t n = 0; n < count; n++) {
        sumX += julianDates[n] - first;
        sumY += errors[n];
    }

    const double meanX = sumX / (double) count;
    const double meanY = sumY / (double) count;
    double sxx = 0;
    double sxy = 0;
    double last = 0;

    for (size_t n = 0; n < count; n++) {
        const double x = julianDates[n] - first;
        sxx += (x - meanX) * (x - meanX);
        sxy += (x - meanX) * (errors[n] - meanY);
        last = x > last ? x : last;
    }

    fit.spanDays = last;
    // Under an hour apart, the sights tell an error, not a rate
    fit.rated = count >= 2 && last >= 1.0 / 24 && sxx > 0;
    fit.secondsPerDay = fit.rated ? sxy / sxx : 0;
    fit.errorAtLast = meanY + fit.secondsPerDay * (last - meanX);

    double squares = 0;

    for (size_t n = 0; n < count; n++) {
        const double x = julianDates[n] - first;
        const double residual = errors[n] - (meanY + fit.secondsPerDay * (x - meanX));
        squares += residual * residual;
    }

    fit.rms = sqrt(squares / (double) count);
    return fit;
}

bool watch_error_of(time_entry_t *entry, double *error) {
    compute_julian_date(&entry->watch);
    const bool found = entry->outcome == 0 && entry->found.year != 0;
    *error = 0;

    if (!found) {
        return false;
    }

    compute_julian_date(&entry->found);
    *error = (entry->watch.julianDate - entry->found.julianDate) * 86400.0;
    return true;
}

// The latest WATCH_RATE_MOST_POINTS, shifted down as more come
void WatchRateSights::add(const time_entry_t &entry, const double error) {
    if (count == WATCH_RATE_MOST_POINTS) {
        memmove(julianDates, julianDates + 1, sizeof(double) * (WATCH_RATE_MOST_POINTS - 1));
        memmove(errors, errors + 1, sizeof(double) * (WATCH_RATE_MOST_POINTS - 1));
        count--;
    }

    julianDates[count] = entry.found.julianDate;
    errors[count] = error;
    last = entry.found;
    count++;
}

watch_rate_t WatchRateSights::fit() const {
    watch_rate_t rate = fit_watch_rate(julianDates, errors, count);
    rate.last = count > 0 ? last : timepoint_t();
    return rate;
}

watch_rate_t watch_rate_now(uint32_t *sights) {
    const uint8_t place = result_log_history();
    ArchiveFile<TimeRecord> &log = time_log_at(place);
    const bool placed = log.setPlace(place);
    const bool opened = placed && file_exists(log.path()) && log.open(false);
    const uint32_t count = opened ? log.getCount() : 0;
    static WatchRateSights kept;
    kept.clear();

    for (uint32_t n = 0; n < count; n++) {
        time_entry_t entry;
        double error = 0;

        if (!log.get(n, &entry)) {
            LOG_ERROR("ER1437", "Watch rate: line %lu of the time log could not be read", (unsigned long) n);
            continue;
        }

        if (watch_error_of(&entry, &error)) {
            kept.add(entry, error);
        }
    }

    if (opened) {
        log.close();
    }

    *sights = count;
    return kept.fit();
}
