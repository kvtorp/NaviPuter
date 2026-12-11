//
// The classic almanac of one day at one place: the rising, setting and meridian passage of the Sun and the Moon, the
// twilights, and the Moon's phase
//

#ifndef NAVIPUTER_DAY_ALMANAC_H
#define NAVIPUTER_DAY_ALMANAC_H

#include <stars_types.h>

// Civil, nautical and astronomical: the Sun's centre 6, 12 and 18 degrees below the horizon
constexpr uint8_t TWILIGHTS = 3;

/*
 * One event of the day. FOUND: at julianDate, UTC, to the second. Without one: ABOVE or BELOW, the body (or the level)
 * stays on that side all day; NONE, it crosses, but the other way only, as the Moon that sets and rises again the next
 * day
 */
typedef struct day_event_t {
    enum : uint8_t { NONE, FOUND, ABOVE, BELOW } state = NONE;
    double julianDate = 0;
    double azimuth = 0;         // Radians, of a rising or setting
    double altitude = NAN;      // Radians, the sextant altitude of a meridian passage; NAN below the horizon
} day_event_t;

/*
 * The day is the place's mean solar day: from its mean midnight, the date's 0h UTC less the longitude's hours, for a
 * day. So the times of a rising and a setting are those of one day as they are lived there, also far east or west.
 * Times are UTC.
 *
 * Rising and setting: the upper limb on the astronomical horizon, as the almanacs define them; the device's refraction
 * at the horizon, at sea level. The Moon's from where the observer stands, its parallax and semi-diameter of the
 * moment. A twilight begins and ends with the Sun's centre the twilight's depth below the horizon, geometrically.
 * Meridian passage: the body on the meridian, to the south or north, at its highest; its sextant altitude there, for the
 * height of eye. The Moon's phase: the part of its disc lit, and whether it waxes, at the place's mean noon
 */
typedef struct day_almanac_t {
    double start = 0;               // The Julian date of the mean midnight, UTC
    day_event_t sunRise;
    day_event_t sunNoon;
    day_event_t sunSet;
    day_event_t dawn[TWILIGHTS];    // Civil, nautical, astronomical: the morning's begins
    day_event_t dusk[TWILIGHTS];    // and the evening's ends
    day_event_t moonRise;
    day_event_t moonNoon;
    day_event_t moonSet;
    double moonLit = 0;             // Of the disc, 0 to 1
    bool moonWaxing = false;        // East of the Sun: the dark limb leads
} day_almanac_t;

/*
 * The almanac of the date at the place, its sextant altitudes for the height of eye in meters. Return value: false if
 * the ephemeris could not give the Sun or the Moon for the whole day; the almanac is then not complete
 */
bool compute_day_almanac(uint32_t year, uint32_t month, uint32_t day, const position_coords &place, double heightOfEye,
                         day_almanac_t *almanac);

#endif //NAVIPUTER_DAY_ALMANAC_H
