#include "stars_ui.h"
#include <angles.h>
#include <device_clock.h>
#include <logging.h>
#include <persistence.h>
#include <places.h>
#include <stars_calc.h>

// The Moon's picture, right of the text: its middle, and its radius down, pixels
static constexpr int32_t MOON_X = 210;
static constexpr int32_t MOON_Y = 50;
static constexpr int32_t MOON_RADIUS_DOWN = 22;
static constexpr uint16_t MOON_LIT = TFT_WHITE;
static constexpr uint16_t MOON_DARK = TFT_DARKGREY;
// Of the calendar: entries on a screen, under the date
static constexpr uint8_t CALENDAR_LINES = 5;


void DayAlmanacView::enter() {
    const position_p origin = places.origin();

    if (origin.provenance == NOT_SET) {
        screen.message.show(parent, "No origin set:\nthe day is computed\nfor the origin");
        return;
    }

    // The place's mean day that holds the time set: its date, where the local mean time is the UTC moved by the
    // longitude's hours
    timepoint_t now = get_now();
    compute_julian_date(&now);
    place = origin.position;
    julianDay = (uint32_t) floor(now.julianDate + 0.5 + place.longitude / 360);
    page = 0;
    compute();
    draw();
}

uint8_t DayAlmanacView::calendarScreens() const {
    return computed ? (uint8_t) ((entryCount + CALENDAR_LINES - 1) / CALENDAR_LINES) : 0;
}

// ; and . turn the page, round; , and / go a day back and on, to the same page of the Sun or the Moon
bool DayAlmanacView::notifyCharacter(const char c) {
    const uint8_t pages = calendarScreens() + PAGES;
    const uint8_t screens = calendarScreens();

    switch (c) {
        case ';':
            page = (uint8_t) (page == 0 ? pages - 1 : page - 1);
            break;
        case '.':
            page = (uint8_t) (page + 1 >= pages ? 0 : page + 1);
            break;
        case ',':
            julianDay--;
            compute();
            page = (uint8_t) (page >= screens ? calendarScreens() + page - screens : 0);
            break;
        case '/':
            julianDay++;
            compute();
            page = (uint8_t) (page >= screens ? calendarScreens() + page - screens : 0);
            break;
        default:
            leave();
            return false;
    }

    draw();
    return false;
}

void DayAlmanacView::compute() {
    screen.clearScreen();
    screen.print("Computing the day");
    screen.update();

    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t date = 0;
    calendar_date_of(julianDay, &year, &month, &date);
    computed = compute_day_almanac(year, month, date, place, Persistence.getHeightOfEye(), &day);
    entryCount = computed ? day_calendar(day, entries) : 0;

    if (!computed) {
        LOG_ERROR("ER0554", "The day's almanac could not be computed");
    }
}

void DayAlmanacView::draw() {
    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t date = 0;
    calendar_date_of(julianDay, &year, &month, &date);

    char text[16];
    snprintf(text, sizeof(text), "%04lu-%02lu-%02lu", (unsigned long) year, (unsigned long) month,
             (unsigned long) date);

    screen.clearScreen();

    if (!computed) {
        screen.printf("%s\nThe ephemeris does\nnot cover the day", text);
        screen.update();
        return;
    }

    const uint8_t screens = calendarScreens();

    if (page < screens) {
        drawCalendar(text, page);
        screen.update();
        return;
    }

    switch (page - screens) {
        case SUN_PAGE:
            drawSun(text);
            break;
        case TWILIGHT_PAGE:
            drawTwilight(text);
            break;
        default:
            drawMoon(text);
            break;
    }

    screen.update();
}

// The time of an event to the minute, UTC, and +1 or -1 if on another date than the page's
static void format_time(char *text, const size_t size, const double julianDate, const uint32_t julianDay) {
    const timepoint_t time = time_at(round(julianDate * 1440) / 1440);
    const int32_t days = (int32_t) julian_day_number(time.year, time.month, time.day) - (int32_t) julianDay;

    const int written = snprintf(text, size, "%02lu:%02lu", (unsigned long) time.hour, (unsigned long) time.minute);

    if (days != 0 && written > 0 && (size_t) written < size) {
        snprintf(text + written, size - written, "%+ld", (long) days);
    }
}

// A rising or a setting: its time, or the side the body keeps to all day
static void format_crossing(char *text, const size_t size, const day_event_t &event, const uint32_t julianDay) {
    switch (event.state) {
        case day_event_t::FOUND:
            format_time(text, size, event.julianDate, julianDay);
            return;
        case day_event_t::ABOVE:
            snprintf(text, size, "up all day");
            return;
        case day_event_t::BELOW:
            snprintf(text, size, "down all day");
            return;
        default:
            snprintf(text, size, "none");
            return;
    }
}

// A twilight's begin or end: its time; light all night, or dark all day, when the Sun keeps above or below the depth
static void format_twilight(char *text, const size_t size, const day_event_t &event, const uint32_t julianDay) {
    switch (event.state) {
        case day_event_t::FOUND:
            format_time(text, size, event.julianDate, julianDay);
            return;
        case day_event_t::ABOVE:
            snprintf(text, size, "light");
            return;
        case day_event_t::BELOW:
            snprintf(text, size, "dark");
            return;
        default:
            snprintf(text, size, "--:--");
            return;
    }
}

// The azimuth of a rising or setting, in whole degrees, after its time
static void format_azimuth(char *text, const size_t size, const day_event_t &event) {
    text[0] = 0;

    if (event.state != day_event_t::FOUND || isnan(event.azimuth)) {
        return;
    }

    snprintf(text, size, " %03ld°", (long) fmod(round(rad2deg(event.azimuth)), 360));
}

// The sextant altitude at the meridian passage, in degrees and minutes, or below the horizon
static void format_altitude(char *text, const size_t size, const day_event_t &event) {
    if (event.state != day_event_t::FOUND) {
        text[0] = 0;
        return;
    }

    if (isnan(event.altitude)) {
        snprintf(text, size, "below");
        return;
    }

    const long minutes = lround(rad2deg(event.altitude) * 60);
    snprintf(text, size, "%s%ld°%02ld'", minutes < 0 ? "-" : "", labs(minutes) / 60, labs(minutes) % 60);
}

// The name of a state of the Sun's light, as the calendar shows it
static const char *light_name(const sun_light_t light) {
    static const char *const NAMES[] = { "Night", "Astr. twilight", "Naut. twilight", "Civil twilight", "Day" };
    return light <= SUN_DAY ? NAMES[light] : "?";
}

// What an entry of the calendar says, after its time
static void format_entry(char *text, const size_t size, const day_entry_t &entry) {
    char angle[16] = {};

    switch (entry.what) {
        case day_entry_t::SUN_AT_START:
        case day_entry_t::TWILIGHT:
            snprintf(text, size, "%s", light_name(entry.light));
            return;
        case day_entry_t::MOON_AT_START:
            snprintf(text, size, "Moon %s", entry.moonUp ? "up" : "down");
            return;
        case day_entry_t::SUNRISE:
            format_azimuth(angle, sizeof(angle), *entry.event);
            snprintf(text, size, "Sunrise%s", angle);
            return;
        case day_entry_t::SUNSET:
            format_azimuth(angle, sizeof(angle), *entry.event);
            snprintf(text, size, "Sunset%s", angle);
            return;
        case day_entry_t::SUN_NOON:
            format_altitude(angle, sizeof(angle), *entry.event);
            snprintf(text, size, "Noon Hs %s", angle);
            return;
        case day_entry_t::MOONRISE:
            format_azimuth(angle, sizeof(angle), *entry.event);
            snprintf(text, size, "Moonrise%s", angle);
            return;
        case day_entry_t::MOONSET:
            format_azimuth(angle, sizeof(angle), *entry.event);
            snprintf(text, size, "Moonset%s", angle);
            return;
        default:
            snprintf(text, size, "Moon noon");
            return;
    }
}

/*
 * The day in the order of its events, in the place's local mean time: from 00:00 at the mean midnight to 24:00 at the
 * next, the UTC moved by the longitude's hours, as the header says. Each line is the state that begins, or the event
 */
void DayAlmanacView::drawCalendar(const char *date, const uint8_t screenIndex) {
    const long offset = lround(place.longitude * 4);
    screen.printf("%s LMT%c%ld:%02ld", date, offset < 0 ? '-' : '+', labs(offset) / 60, labs(offset) % 60);

    for (uint8_t i = screenIndex * CALENDAR_LINES; i < entryCount && i < (screenIndex + 1) * CALENDAR_LINES; i++) {
        char text[24];
        format_entry(text, sizeof(text), entries[i]);
        const long minutes = lround((entries[i].julianDate - day.start) * 1440);
        screen.printf("\n%02ld:%02ld %s", minutes / 60, minutes % 60, text);
    }
}

void DayAlmanacView::drawSun(const char *date) {
    char rise[16];
    char riseAzimuth[8];
    char noon[16];
    char altitude[16];
    char set[16];
    char setAzimuth[8];
    format_crossing(rise, sizeof(rise), day.sunRise, julianDay);
    format_azimuth(riseAzimuth, sizeof(riseAzimuth), day.sunRise);
    format_crossing(noon, sizeof(noon), day.sunNoon, julianDay);
    format_altitude(altitude, sizeof(altitude), day.sunNoon);
    format_crossing(set, sizeof(set), day.sunSet, julianDay);
    format_azimuth(setAzimuth, sizeof(setAzimuth), day.sunSet);

    screen.printf("Sun %s UTC\n", date);
    screen.printf("Rise %s%s\n", rise, riseAzimuth);
    screen.printf("Noon %s\n", noon);
    screen.printf("  Hs %s\n", altitude);
    screen.printf("Set  %s%s\n", set, setAzimuth);
    screen.print("; . page   , / day");
}

void DayAlmanacView::drawTwilight(const char *date) {
    static const char *const NAMES[TWILIGHTS] = { "Civil", "Naut.", "Astr." };

    screen.printf("Twilight %s\n", date);
    screen.print("      Begins Ends");

    for (uint8_t i = 0; i < TWILIGHTS; i++) {
        // The Sun never as deep as the twilight's depth: it lasts all night, as the light nights of the north in
        // summer; never as high: dark all day, in the polar night
        const bool allNight = day.dawn[i].state == day_event_t::ABOVE && day.dusk[i].state == day_event_t::ABOVE;
        const bool allDark = day.dawn[i].state == day_event_t::BELOW && day.dusk[i].state == day_event_t::BELOW;

        if (allNight || allDark) {
            screen.printf("\n%-5s %s", NAMES[i], allNight ? "lasts all night" : "dark all day");
            continue;
        }

        char begins[16];
        char ends[16];
        format_twilight(begins, sizeof(begins), day.dawn[i], julianDay);
        format_twilight(ends, sizeof(ends), day.dusk[i], julianDay);
        screen.printf("\n%-5s %-6s %s", NAMES[i], begins, ends);
    }
}

/*
 * Lit on the side of the Sun: west, right, while it waxes. On each line the lit part runs from the limb on that side to
 * the terminator, which crosses from that limb (new) to the other (full) as the part lit grows
 */
static void draw_phase(const double lit, const bool waxing) {
    const double across = PIXEL_ASPECT;
    const double side = waxing ? 1 : -1;

    screen.canvas->fillEllipse(MOON_X, MOON_Y, (int32_t) lround(MOON_RADIUS_DOWN * across), MOON_RADIUS_DOWN,
                               MOON_DARK);

    for (int32_t y = -MOON_RADIUS_DOWN; y <= MOON_RADIUS_DOWN; y++) {
        const double half = across * sqrt((double) (MOON_RADIUS_DOWN * MOON_RADIUS_DOWN - y * y));
        const double limb = side * half;
        const double terminator = side * half * (1 - 2 * lit);
        const int32_t left = (int32_t) lround(fmin(limb, terminator));
        const int32_t right = (int32_t) lround(fmax(limb, terminator));

        if (right > left) {
            screen.canvas->drawFastHLine(MOON_X + left, MOON_Y + y, right - left + 1, MOON_LIT);
        }
    }
}

void DayAlmanacView::drawMoon(const char *date) {
    char rise[16];
    char riseAzimuth[8];
    char noon[16];
    char altitude[16];
    char set[16];
    char setAzimuth[8];
    format_crossing(rise, sizeof(rise), day.moonRise, julianDay);
    format_azimuth(riseAzimuth, sizeof(riseAzimuth), day.moonRise);
    format_crossing(noon, sizeof(noon), day.moonNoon, julianDay);
    format_altitude(altitude, sizeof(altitude), day.moonNoon);
    format_crossing(set, sizeof(set), day.moonSet, julianDay);
    format_azimuth(setAzimuth, sizeof(setAzimuth), day.moonSet);

    screen.printf("Moon %s\n", date);
    screen.printf("Rise %s%s\n", rise, riseAzimuth);
    screen.printf("Noon %s\n", noon);
    screen.printf("  Hs %s\n", altitude);
    screen.printf("Set  %s%s\n", set, setAzimuth);
    screen.printf("%.0f%% %s", day.moonLit * 100, day.moonWaxing ? "waxing" : "waning");

    draw_phase(day.moonLit, day.moonWaxing);
}
