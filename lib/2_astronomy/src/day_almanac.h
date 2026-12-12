//
// The classic almanac of one day at one place: the rising, setting and meridian passage of the Sun and the Moon, the
// twilights, and the Moon's phase
//

#ifndef NAVIPUTER_DAY_ALMANAC_H
#define NAVIPUTER_DAY_ALMANAC_H

#include <stars_types.h>

// Civil, nautical and astronomical: the Sun's centre 6, 12 and 18 degrees below the horizon
constexpr uint8_t TWILIGHTS = 3;

// The light of the Sun, darkest first: below the astronomical twilight, in one of the twilights, or above the horizon
typedef enum : uint8_t { SUN_NIGHT, SUN_ASTRONOMICAL, SUN_NAUTICAL, SUN_CIVIL, SUN_DAY } sun_light_t;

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
 * The day is the place's apparent solar day: from the Sun's passage of the meridian below the pole, midnight, through
 * its passage above, noon, to the next midnight. The date's: the one whose midnights are nearest its mean midnights,
 * its 0h UTC less the longitude's hours. So the times of a rising and a setting are those of one day as they are lived
 * there, also far east or west. Times are UTC. At a pole, without the Sun's azimuth, the mean day.
 *
 * Rising and setting: the upper limb on the astronomical horizon, as the almanacs define them; the device's refraction
 * at the horizon, at sea level. The Moon's from where the observer stands, its parallax and semi-diameter of the
 * moment. A twilight begins and ends with the Sun's centre the twilight's depth below the horizon, geometrically.
 * Meridian passage: the body on the meridian, to the south or north, at its highest; its sextant altitude there, for the
 * height of eye. The Moon's phase: the part of its disc lit, and whether it waxes, halfway through the day
 */
typedef struct day_almanac_t {
    double start = 0;               // The Julian date of the midnight that begins the day, UTC
    double end = 0;                 // and of the one that ends it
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
    sun_light_t lightAtStart = SUN_NIGHT;   // At the midnight that begins the day
    bool moonUpAtStart = false;             // Its upper limb above the horizon, then
} day_almanac_t;

/*
 * The almanac of the date at the place, its sextant altitudes for the height of eye in meters. Return value: false if
 * the ephemeris could not give the Sun or the Moon for the whole day; the almanac is then not complete
 */
bool compute_day_almanac(uint32_t year, uint32_t month, uint32_t day, const position_coords &place, double heightOfEye,
                         day_almanac_t *almanac);

/*
 * The day as a calendar of events and states, in the order of their times: a timeline, its states the stretches
 * between, its events the dividers. It begins with midnight and the Sun's light then, and ends with the next midnight.
 *
 * Events: midnight, dawn (the astronomical twilight begins), sunrise, noon, sunset, dusk (the astronomical twilight
 * ends), and the Moon's rising, meridian passage and setting. States: the Sun's light, night, the three twilights and
 * day, each from its time on; the twilights between begin as the Sun passes their depths, with no event of their own.
 * An event that brings a state comes just before it, at the same time.
 *
 * Every entry carries the states from its time on, the Sun's light and whether the Moon is up: the Moon's for a timeline
 * of its own, as its rising and setting have no state lines
 */
typedef struct day_entry_t {
    enum : uint8_t {
        LIGHT, MIDNIGHT, DAWN, SUNRISE, SUN_NOON, SUNSET, DUSK, MOONRISE, MOON_NOON, MOONSET
    } what = LIGHT;                         // LIGHT: a state, the Sun's light from here; the others are events
    double julianDate = 0;
    const day_event_t *event = nullptr;     // In the almanac; none for midnight and the states
    sun_light_t light = SUN_NIGHT;          // From this time on
    bool moonUp = false;
} day_entry_t;

// The midnights and the light at the start; the Sun's eight crossings, each a state, dawn, sunrise, sunset and dusk an
// event besides; noon; the Moon's three events
constexpr uint8_t DAY_ENTRIES = 3 + 8 + 4 + 1 + 3;

// The calendar of the almanac's day, into entries; the count. The entries point into the almanac
uint8_t day_calendar(const day_almanac_t &almanac, day_entry_t entries[DAY_ENTRIES]);

#endif //NAVIPUTER_DAY_ALMANAC_H
