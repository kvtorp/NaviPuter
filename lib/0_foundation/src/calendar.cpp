#include "calendar.h"

/*
 * The proleptic Gregorian calendar in eras of 400 years, 146097 days, each starting on 1 March, so that the leap day
 * falls at the end of the year (Howard Hinnant, chrono-compatible low-level date algorithms)
 */
static int64_t floor_divide(const int64_t a, const int64_t b) {
    return a / b - (a % b != 0 && (a < 0) != (b < 0) ? 1 : 0);
}

int64_t days_from_date(int64_t year, int64_t month, const int64_t day) {
    // The month first: 13 is January of the next year, 0 December of the one before
    year += floor_divide(month - 1, 12);
    month = month - 1 - 12 * floor_divide(month - 1, 12) + 1;

    // Then the day, counted on from the first of the month
    const int64_t y = month <= 2 ? year - 1 : year;
    const int64_t era = floor_divide(y, 400);
    const int64_t yearOfEra = y - era * 400;
    const int64_t dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5;
    const int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;

    return era * 146097 + dayOfEra - 719468 + (day - 1);
}

void date_from_days(const int64_t days, uint32_t *year, uint32_t *month, uint32_t *day) {
    const int64_t z = days + 719468;
    const int64_t era = floor_divide(z, 146097);
    const int64_t dayOfEra = z - era * 146097;
    const int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const int64_t monthIndex = (5 * dayOfYear + 2) / 153;
    const int64_t m = monthIndex < 10 ? monthIndex + 3 : monthIndex - 9;

    *day = (uint32_t) (dayOfYear - (153 * monthIndex + 2) / 5 + 1);
    *month = (uint32_t) m;
    *year = (uint32_t) (yearOfEra + era * 400 + (m <= 2 ? 1 : 0));
}

bool normalise_date(uint32_t *year, uint32_t *month, uint32_t *day) {
    uint32_t y = 0;
    uint32_t m = 0;
    uint32_t d = 0;
    date_from_days(days_from_date(*year, *month, *day), &y, &m, &d);

    const bool changed = y != *year || m != *month || d != *day;
    *year = y;
    *month = m;
    *day = d;
    return changed;
}

uint32_t days_in_month(const uint32_t year, const uint32_t month) {
    return (uint32_t) (days_from_date(year, (int64_t) month + 1, 1) - days_from_date(year, month, 1));
}

// 1970-01-01 was a Thursday
const char *weekday_name(const uint32_t year, const uint32_t month, const uint32_t day) {
    static const char *const NAMES[] = { "Thu", "Fri", "Sat", "Sun", "Mon", "Tue", "Wed" };
    const int64_t days = days_from_date(year, month, day);

    return NAMES[days - 7 * floor_divide(days, 7)];
}
