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

    // The day that holds the time set: the date's mean day first, then the one before or after if the time falls
    // between the mean and the apparent midnight
    timepoint_t now = get_now();
    compute_julian_date(&now);
    place = origin.position;
    julianDay = (uint32_t) floor(now.julianDate + 0.5 + place.longitude / 360);
    selected = 0;
    compute();

    const int8_t step = computed && now.julianDate < day.start ? -1 : computed && now.julianDate >= day.end ? 1 : 0;

    if (step != 0) {
        julianDay += step;
        compute();
    }

    // On the calendar, at the last entry the time set has passed
    for (uint8_t i = 1; i < entryCount && entries[i].julianDate <= now.julianDate; i++) {
        selected = i;
    }

    draw();
}

// Back from the message that the time is set: the same entry
void DayAlmanacView::resume() {
    draw();
}

/*
 * ; and . move along the calendar's entries, one by one, and on through the pages of the Sun, the twilights and the
 * Moon, round; , and / go a day back and on, to the same place. Any other key leaves
 */
bool DayAlmanacView::notifyCharacter(const char c) {
    const uint8_t places = (uint8_t) (entryCount + PAGES);

    switch (c) {
        case ';':
            selected = (uint8_t) (selected == 0 ? places - 1 : selected - 1);
            break;
        case '.':
            selected = (uint8_t) (selected + 1 >= places ? 0 : selected + 1);
            break;
        case ',':
        case '/': {
            const bool onPage = selected >= entryCount;
            const uint8_t pageIndex = (uint8_t) (selected - entryCount);
            julianDay += c == '/' ? 1 : -1;
            compute();
            selected = onPage ? (uint8_t) (entryCount + pageIndex) : selected < entryCount ? selected : 0;
            break;
        }
        default:
            leave();
            return false;
    }

    draw();
    return false;
}

// On the calendar: the device's time set to the entry's, to the minute shown, for planning the sights then
void DayAlmanacView::notifyEnter() {
    if (selected >= entryCount) {
        return;
    }

    const timepoint_t time = time_at(round(entries[selected].julianDate * 1440) / 1440);
    set_now(time);
    LOG_STATUS("Device time set from the day's calendar: %04lu-%02lu-%02lu %02lu:%02lu", (unsigned long) time.year,
               (unsigned long) time.month, (unsigned long) time.day, (unsigned long) time.hour,
               (unsigned long) time.minute);

    char text[96];
    snprintf(text, sizeof(text), "Time set to\n%04lu-%02lu-%02lu %02lu:%02lu UTC\nPlan the sights in\nOrtho > Plan > New",
             (unsigned long) time.year, (unsigned long) time.month, (unsigned long) time.day,
             (unsigned long) time.hour, (unsigned long) time.minute);
    screen.message.show(this, text);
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

    if (selected < entryCount) {
        drawCalendar(text);
        screen.update();
        return;
    }

    switch (selected - entryCount) {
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

// The states of the Sun's light: their names, and their colours, the sky's, from night to day
static const char *const LIGHT_NAMES[] = { "Night", "Astronomical", "Nautical", "Civil", "Day" };

static constexpr uint16_t rgb565(const uint8_t red, const uint8_t green, const uint8_t blue) {
    return (uint16_t) (((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3));
}

static constexpr uint16_t LIGHT_COLOURS[] = {
    rgb565(16, 16, 72), rgb565(24, 40, 140), rgb565(48, 96, 200), rgb565(130, 180, 240), rgb565(250, 220, 80)
};

// The swatch of a state, in a character's room before its name: pixels
static constexpr int32_t SWATCH_WIDTH = 10;
static constexpr int32_t SWATCH_TOP = 3;
static constexpr int32_t SWATCH_HEIGHT = 12;

// What an event of the calendar says, after its time
static void format_event(char *text, const size_t size, const day_entry_t &entry) {
    char angle[16] = {};

    switch (entry.what) {
        case day_entry_t::MIDNIGHT:
            snprintf(text, size, "Midnight");
            return;
        case day_entry_t::DAWN:
            snprintf(text, size, "Dawn");
            return;
        case day_entry_t::DUSK:
            snprintf(text, size, "Dusk");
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
 * The day as a timeline, written down: events and states in the order of their times, UTC, a screen of them at a time,
 * the one with the marked entry. A state has its colour before its name, as the stretch it begins would have in a
 * diagram; an event is a divider. +1 or -1 after a time on another date than the day's, and room for it on every line
 * if the day has one
 */
void DayAlmanacView::drawCalendar(const char *date) {
    bool otherDates = false;

    for (uint8_t i = 0; i < entryCount; i++) {
        char time[16];
        format_time(time, sizeof(time), entries[i].julianDate, julianDay);
        otherDates = otherDates || strlen(time) > 5;
    }

    screen.printf("%s UTC", date);
    const uint8_t first = (uint8_t) (selected / CALENDAR_LINES * CALENDAR_LINES);

    for (uint8_t i = first; i < entryCount && i < first + CALENDAR_LINES; i++) {
        const day_entry_t &entry = entries[i];
        char time[16];
        format_time(time, sizeof(time), entry.julianDate, julianDay);
        screen.printf("\n%s%-*s ", i == selected ? "▶" : " ", otherDates ? 7 : 5, time);

        if (entry.what != day_entry_t::LIGHT) {
            char text[24];
            format_event(text, sizeof(text), entry);
            screen.print(text);
            continue;
        }

        // The swatch over the room the spaces made, as printing would clear it
        const int32_t x = screen.canvas->getCursorX();
        const int32_t y = screen.canvas->getCursorY();
        screen.print("  ");
        screen.canvas->fillRect(x, y + SWATCH_TOP, SWATCH_WIDTH, SWATCH_HEIGHT, LIGHT_COLOURS[entry.light]);
        screen.canvas->drawRect(x, y + SWATCH_TOP, SWATCH_WIDTH, SWATCH_HEIGHT, TFT_DARKGREY);
        screen.print(entry.light <= SUN_DAY ? LIGHT_NAMES[entry.light] : "?");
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
