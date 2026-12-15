//
// The Gregorian calendar in whole days: a date counted from a fixed day and back, so that a date typed past the end of
// its month carries into the next, as 2028-02-36 is 2028-03-07 (info/ui-consistency.md, R3), and the day of the week
//

#ifndef NAVIPUTER_CALENDAR_H
#define NAVIPUTER_CALENDAR_H

#include <stdint.h>

// The days from 1970-01-01 to a date. Any month and day are taken: month 13 is January of the next year, day 0 the
// last of the month before, day 36 of February the 5th or 7th of March
int64_t days_from_date(int64_t year, int64_t month, int64_t day);

// The date of a count of days from 1970-01-01
void date_from_days(int64_t days, uint32_t *year, uint32_t *month, uint32_t *day);

// A date carried into the calendar: true if it changed, as 2028-02-36 to 2028-03-07
bool normalise_date(uint32_t *year, uint32_t *month, uint32_t *day);

// The days of a month, February with the Gregorian leap years
uint32_t days_in_month(uint32_t year, uint32_t month);

// The day of the week of a date, as Mon to Sun
const char *weekday_name(uint32_t year, uint32_t month, uint32_t day);

#endif //NAVIPUTER_CALENDAR_H
