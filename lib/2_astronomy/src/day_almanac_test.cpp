#include "stars_test.h"
#include "day_almanac.h"
#include <self_test.h>
#include <angles.h>
#include <geodesy.h>
#include <logging.h>

/*
 * The day's almanac against Skyfield 1.53 from JPL DE440, under the device's own definitions: UT1 = UTC, TT 69.184 s
 * after, the upper limb on the horizon with Bennett's refraction for 24 C and 1013.25 hPa, the Moon's semi-diameter of
 * the moment, the twilights by the geometric altitude of the Sun's centre, meridian passage where the azimuth passes
 * south or north. Seconds from the day's mean midnight. Made with skyfield's find_discrete, sampling every 20 minutes
 * as the device does
 */

// Seconds: the device gives the first whole second after the event
static constexpr double SECONDS_TOLERANCE = 2;
static constexpr double AZIMUTH_TOLERANCE = 0.05;       // Degrees
static constexpr double ALTITUDE_TOLERANCE = 0.1 / 60;  // Degrees: a tenth of a minute
static constexpr double LIT_TOLERANCE = 0.002;

// Not an event of the day: the state expected instead
static constexpr double ABOVE = -1;
static constexpr double BELOW = -2;
static constexpr double NO_EVENT = -3;
static constexpr double NOT_SEEN = NAN;                 // A meridian passage below the horizon: no sextant altitude

typedef struct reference_event_t {
    double second;          // Or ABOVE, BELOW, NO_EVENT
    double angle;           // Degrees: the azimuth of a rising or setting, the sextant altitude of a passage
} reference_event_t;

typedef struct reference_day_t {
    const char *name;
    double latitude;
    double longitude;
    uint32_t year;
    uint32_t month;
    uint32_t day;
    double start;                       // The Julian date of the mean midnight
    reference_event_t sunRise, sunNoon, sunSet;
    double dawn[TWILIGHTS];
    double dusk[TWILIGHTS];
    reference_event_t moonRise, moonNoon, moonSet;
    double lit;
} reference_day_t;

static const reference_day_t DAYS[] = {
    { "Sitges", 41 + 14.8 / 60, 1 + 47.5 / 60, 2026, 12, 17, 2461391.495023,
      { 26394.0, 120.985 }, { 42965.3, 25.422 }, { 59533.1, 238.997 },
      { 24511.8, 22424.9, 20408.1 }, { 61415.3, 63502.2, 65518.9 },
      { 43097.7, 87.178 }, { 65777.2, 51.953 }, { NO_EVENT, 0 }, 0.5275 },
    // Polar night: the Sun stays down, its passage below the horizon; civil twilight at noon
    { "Tromso", 69.65, 18.96, 2026, 12, 17, 2461391.447338,
      { BELOW, 0 }, { 42963.5, NOT_SEEN }, { BELOW, 0 },
      { 35000.5, 28767.8, 24074.4 }, { 50918.0, 57150.0, 61842.4 },
      { 42257.6, 84.978 }, { 65653.2, 22.996 }, { NO_EVENT, 0 }, 0.5226 },
    // Midnight sun: up all day, and never as deep as civil twilight
    { "Tromso", 69.65, 18.96, 2026, 6, 21, 2461212.447338,
      { ABOVE, 0 }, { 43307.9, 43.803 }, { ABOVE, 0 },
      { ABOVE, ABOVE, ABOVE }, { ABOVE, ABOVE, ABOVE },
      { 41630.8, 88.984 }, { 64099.9, 18.403 }, { 84556.0, 262.352 }, 0.4528 },
    // Light nights, "lyse naetter": the Sun no deeper than 10.5 degrees, so civil twilight ends, nautical never begins
    { "Tisvildeleje", 56.06, 12.08, 2026, 6, 21, 2461212.466447,
      { 11575.2, 42.823 }, { 43308.4, 57.387 }, { 75041.2, 317.176 },
      { 7780.5, ABOVE, ABOVE }, { 78835.7, ABOVE, ABOVE },
      { 41836.1, 89.575 }, { 64149.2, 31.947 }, { 85338.8, 264.969 }, 0.4548 },
    // Far east: the day begins at 11:01 UTC the day before
    { "Auckland", -36.85, 174.76, 2026, 12, 17, 2461391.014560,
      { 16531.9, 120.379 }, { 42950.9, 76.498 }, { 69375.1, 239.590 },
      { 14683.5, 12385.6, 9807.5 }, { 71224.6, 73524.3, 76105.4 },
      { 42224.3, 90.763 }, { 64543.8, 51.751 }, { 86309.8, 273.003 }, 0.4786 },
};

static decltype(day_event_t::state) expected_state(const double second) {
    return second == ABOVE ? day_event_t::ABOVE : second == BELOW ? day_event_t::BELOW
           : second == NO_EVENT ? day_event_t::NONE : day_event_t::FOUND;
}

// The event's time, and its azimuth (a rising or setting) or its sextant altitude (a passage)
static void check_event(self_test_t *test, const char *place, const char *what, const day_event_t &event,
                        const double start, const reference_event_t &reference, const bool passage) {
    char name[96];
    const auto expected = expected_state(reference.second);

    if (expected != day_event_t::FOUND) {
        snprintf(name, sizeof(name), "%s: %s, none, state %d", place, what, (int) expected);
        check_true(test, name, event.state == expected);
        return;
    }

    snprintf(name, sizeof(name), "%s: %s, seconds from mean midnight", place, what);
    const double second = (event.julianDate - start) * 86400;
    check_near(test, name, event.state == day_event_t::FOUND ? second : NAN, reference.second, SECONDS_TOLERANCE, "s");

    if (!passage) {
        snprintf(name, sizeof(name), "%s: %s, azimuth", place, what);
        check_angle(test, name, rad2deg(event.azimuth), reference.angle, AZIMUTH_TOLERANCE);
        return;
    }

    if (isnan(reference.angle)) {
        snprintf(name, sizeof(name), "%s: %s, below the horizon, no altitude", place, what);
        check_true(test, name, isnan(event.altitude));
        return;
    }

    snprintf(name, sizeof(name), "%s: %s, sextant altitude at no height of eye", place, what);
    check_near(test, name, rad2deg(event.altitude), reference.angle, ALTITUDE_TOLERANCE, "°");
}

static void check_twilight(self_test_t *test, const char *place, const char *what, const uint8_t i,
                           const day_event_t &event, const double start, const double reference) {
    char name[96];
    const auto expected = expected_state(reference);

    if (expected != day_event_t::FOUND) {
        snprintf(name, sizeof(name), "%s: %s %u, none, state %d", place, what, i, (int) expected);
        check_true(test, name, event.state == expected);
        return;
    }

    snprintf(name, sizeof(name), "%s: %s %u, seconds from mean midnight", place, what, i);
    const double second = (event.julianDate - start) * 86400;
    check_near(test, name, event.state == day_event_t::FOUND ? second : NAN, reference, SECONDS_TOLERANCE, "s");
}

void test_day_almanac(self_test_t *test) {
    for (const reference_day_t &reference : DAYS) {
        char name[96];
        const position_coords place = position_at_lat_lon(reference.latitude, reference.longitude);

        day_almanac_t day;
        const bool computed = compute_day_almanac(reference.year, reference.month, reference.day, place, 0, &day);
        snprintf(name, sizeof(name), "%s %04lu-%02lu-%02lu: computed", reference.name, (unsigned long) reference.year,
                 (unsigned long) reference.month, (unsigned long) reference.day);

        if (!check_true(test, name, computed)) {
            continue;
        }

        snprintf(name, sizeof(name), "%s: the day begins at the mean midnight, Julian date", reference.name);
        check_near(test, name, day.start, reference.start, 0.5 / 86400, "");

        check_event(test, reference.name, "sunrise", day.sunRise, day.start, reference.sunRise, false);
        check_event(test, reference.name, "Sun's meridian passage", day.sunNoon, day.start, reference.sunNoon, true);
        check_event(test, reference.name, "sunset", day.sunSet, day.start, reference.sunSet, false);

        for (uint8_t i = 0; i < TWILIGHTS; i++) {
            check_twilight(test, reference.name, "twilight begins", i, day.dawn[i], day.start, reference.dawn[i]);
            check_twilight(test, reference.name, "twilight ends", i, day.dusk[i], day.start, reference.dusk[i]);
        }

        check_event(test, reference.name, "moonrise", day.moonRise, day.start, reference.moonRise, false);
        check_event(test, reference.name, "Moon's meridian passage", day.moonNoon, day.start, reference.moonNoon, true);
        check_event(test, reference.name, "moonset", day.moonSet, day.start, reference.moonSet, false);

        snprintf(name, sizeof(name), "%s: the Moon's part lit at mean noon", reference.name);
        check_near(test, name, day.moonLit, reference.lit, LIT_TOLERANCE, "");

        // All the days fall between a new moon and the full one after it
        snprintf(name, sizeof(name), "%s: the Moon waxes", reference.name);
        check_true(test, name, day.moonWaxing);
    }
}
