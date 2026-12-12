#include "stars_ui.h"
#include <angles.h>
#include <device_clock.h>
#include <logging.h>
#include <persistence.h>
#include <places.h>
#include <stars_calc.h>
#include <string.h>

// The plan opened from the day, for the mark's time at the origin
static PlanWizard dayPlanWizard;

// Pixels on the canvas, top down: the header, the Moon's row of signs, the Sun's, the line, the mark, its name
static constexpr int32_t MOON_ROW = 25;
static constexpr int32_t SUN_ROW = 37;
static constexpr int32_t LINE_TOP = 46;
static constexpr int32_t LINE_HEIGHT = 12;
static constexpr int32_t LINE_LEFT = 4;
static constexpr int32_t LINE_WIDTH = 226;
static constexpr int32_t TICK_OVER = 3;             // Midnight and noon: their ticks reach above and below the line
static constexpr int32_t MARK_TOP = LINE_TOP + LINE_HEIGHT + 3;
static constexpr int32_t MARK_HEIGHT = 6;
static constexpr int32_t MARK_HALF_WIDTH = 4;
static constexpr int32_t LABEL_TOP = MARK_TOP + MARK_HEIGHT + 1;
static constexpr int32_t SIGN_RADIUS = 4;
static constexpr int32_t ARROW_LENGTH = 7;
static constexpr size_t LINE_CHARACTERS = 23;

static constexpr uint16_t rgb565(const uint8_t red, const uint8_t green, const uint8_t blue) {
    return (uint16_t) (((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3));
}

// The states of the Sun's light, night to day: the sky's colours, the night's light enough to be seen on black
static constexpr uint16_t LIGHT_COLOURS[] = {
    rgb565(28, 28, 100), rgb565(30, 50, 160), rgb565(50, 100, 210), rgb565(130, 180, 240), rgb565(250, 220, 80)
};
static constexpr uint16_t SUN_COLOUR = TFT_YELLOW;
static constexpr uint16_t MOON_COLOUR = TFT_LIGHTGREY;

// The Moon's picture on the details: its middle, and its radius down
static constexpr int32_t MOON_X = 200;
static constexpr int32_t MOON_Y = 46;
static constexpr int32_t MOON_RADIUS_DOWN = 22;
static constexpr uint16_t MOON_LIT = TFT_WHITE;
static constexpr uint16_t MOON_DARK = TFT_DARKGREY;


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
    showingDetails = false;
    compute();

    const int8_t step = computed && now.julianDate < day.start ? -1 : computed && now.julianDate >= day.end ? 1 : 0;

    if (step != 0) {
        julianDay += step;
        compute();
    }

    markAt(now.julianDate);
    draw();
}

// Back from the plan: the day as it was
void DayAlmanacView::resume() {
    showingDetails = false;
    draw();
}

/*
 * The mark stands at the events, and at the states that begin without one: the twilights in between. Not at the light
 * the day begins with, nor at a state that comes with its event: dawn, sunrise, sunset and dusk stand for theirs
 */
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
    stopCount = 0;

    for (uint8_t i = 0; i < entryCount; i++) {
        const bool withEvent = entries[i].what == day_entry_t::LIGHT
                               && (i == 0 || entries[i - 1].julianDate == entries[i].julianDate);
        stops[stopCount] = i;
        stopCount = withEvent ? stopCount : (uint8_t) (stopCount + 1);
    }

    stop = stop < stopCount ? stop : 0;

    if (!computed) {
        LOG_ERROR("ER0554", "The day's almanac could not be computed");
    }
}

// The mark at the last stop the time has reached, to the minute: the time set from a stop is its minute, rounded
void DayAlmanacView::markAt(const double julianDate) {
    stop = 0;

    for (uint8_t i = 1; i < stopCount && entries[stops[i]].julianDate <= julianDate + 30.0 / 86400; i++) {
        stop = i;
    }
}

// The details there are of an event: its azimuth or altitude, and the Moon's phase
static bool has_details(const day_entry_t &entry) {
    return entry.event != nullptr && entry.what != day_entry_t::DAWN && entry.what != day_entry_t::DUSK;
}

// The day before or after, the mark as near the time as the day has a stop
void DayAlmanacView::stepDay(const int8_t step, const double julianDate) {
    julianDay += step;
    compute();
    markAt(julianDate);
}

void DayAlmanacView::showDetails() {
    showingDetails = stopCount > 0 && has_details(entries[stops[stop]]);
    draw();
}

/*
 * , and / move the mark; past the first stop into the day before, at its last event, past the last into the day after,
 * at its first: the midnight between is one, the same in both. ; and . go a day back and on, the mark at the same time
 * of day. Other keys do nothing
 */
bool DayAlmanacView::notifyCharacter(const char c) {
    if (c == '1') {
        plan();
        return false;
    }

    if (showingDetails) {
        if (c == '0') {
            showingDetails = false;
            draw();
        }

        return false;
    }

    const double timeOfDay = stopCount > 0 ? entries[stops[stop]].julianDate - day.start : 0;

    switch (c) {
        case ',':
            if (stop > 0) {
                stop--;
                break;
            }

            stepDay(-1, day.end);
            stop = stopCount > 1 ? (uint8_t) (stopCount - 2) : 0;
            break;
        case '/':
            if (stop + 1 < stopCount) {
                stop++;
                break;
            }

            stepDay(1, day.start);
            stop = stopCount > 1 ? 1 : 0;
            break;
        case ';':
            stepDay(-1, 0);
            markAt(day.start + timeOfDay);
            break;
        case '.':
            stepDay(1, 0);
            markAt(day.start + timeOfDay);
            break;
        case '0':
            showDetails();
            return false;
        default:
            return false;
    }

    draw();
    return false;
}

// Esc: from the details back to the line, from the line out
void DayAlmanacView::notifyEsc() {
    if (showingDetails) {
        showingDetails = false;
        draw();
        return;
    }

    leave();
}

// Enter: the details, or back from them
void DayAlmanacView::notifyEnter() {
    if (showingDetails) {
        showingDetails = false;
        draw();
        return;
    }

    showDetails();
}

// The device's time set to the mark's, to the minute shown, and on to plan the sights then, at the origin
void DayAlmanacView::plan() {
    if (stopCount == 0) {
        return;
    }

    const timepoint_t time = time_at(round(entries[stops[stop]].julianDate * 1440) / 1440);
    set_now(time);
    LOG_STATUS("Device time set from the day: %04lu-%02lu-%02lu %02lu:%02lu", (unsigned long) time.year,
               (unsigned long) time.month, (unsigned long) time.day, (unsigned long) time.hour,
               (unsigned long) time.minute);
    dayPlanWizard.openHereAndNow(this);
}


// The time of an event to the minute, UTC, and +1 or -1 if on another date than the day's
static void format_time(char *text, const size_t size, const double julianDate, const uint32_t julianDay) {
    const timepoint_t time = time_at(round(julianDate * 1440) / 1440);
    const int32_t days = (int32_t) julian_day_number(time.year, time.month, time.day) - (int32_t) julianDay;

    const int written = snprintf(text, size, "%02lu:%02lu", (unsigned long) time.hour, (unsigned long) time.minute);

    if (days != 0 && written > 0 && (size_t) written < size) {
        snprintf(text + written, size - written, "%+ld", (long) days);
    }
}

// What the mark's entry is called: the event, or the twilight that begins
static const char *stop_name(const day_entry_t &entry) {
    static const char *const LIGHTS[] = { "Night", "Astr. twilight", "Naut. twilight", "Civil twilight", "Day" };

    switch (entry.what) {
        case day_entry_t::MIDNIGHT:
            return "Midnight";
        case day_entry_t::DAWN:
            return "Dawn";
        case day_entry_t::SUNRISE:
            return "Sunrise";
        case day_entry_t::SUN_NOON:
            return "Noon";
        case day_entry_t::SUNSET:
            return "Sunset";
        case day_entry_t::DUSK:
            return "Dusk";
        case day_entry_t::MOONRISE:
            return "Moonrise";
        case day_entry_t::MOON_NOON:
            return "Moon's passage";
        case day_entry_t::MOONSET:
            return "Moonset";
        default:
            return entry.light <= SUN_DAY ? LIGHTS[entry.light] : "?";
    }
}

static int32_t line_x(const day_almanac_t &day, const double julianDate) {
    return LINE_LEFT + (int32_t) lround((julianDate - day.start) / (day.end - day.start) * LINE_WIDTH);
}

static bool is_moon(const day_entry_t &entry) {
    return entry.what == day_entry_t::MOONRISE || entry.what == day_entry_t::MOON_NOON
           || entry.what == day_entry_t::MOONSET;
}

static bool is_sun(const day_entry_t &entry) {
    return entry.what == day_entry_t::SUNRISE || entry.what == day_entry_t::SUN_NOON || entry.what == day_entry_t::SUNSET;
}

// A small Sun, rays round it
static void draw_sun(const int32_t x, const int32_t y) {
    screen.canvas->fillCircle(x, y, SIGN_RADIUS - 1, SUN_COLOUR);

    for (uint8_t ray = 0; ray < 8; ray++) {
        const double angle = ray * M_PI / 4;
        screen.canvas->drawPixel(x + (int32_t) lround(cos(angle) * (SIGN_RADIUS + 1)),
                                 y + (int32_t) lround(sin(angle) * (SIGN_RADIUS + 1)), SUN_COLOUR);
    }
}

// A small crescent Moon
static void draw_crescent(const int32_t x, const int32_t y) {
    screen.canvas->fillCircle(x, y, SIGN_RADIUS, MOON_COLOUR);
    screen.canvas->fillCircle(x + 2, y - 1, SIGN_RADIUS - 1, TFT_BLACK);
}

// A flat arrow beside a sign, up for a rising, down for a setting
static void draw_arrow(const int32_t x, const int32_t y, const bool up, const uint16_t colour) {
    const int32_t top = y - ARROW_LENGTH / 2;
    const int32_t tip = up ? top : top + ARROW_LENGTH - 1;
    const int32_t back = up ? 2 : -2;

    screen.canvas->drawFastVLine(x, top, ARROW_LENGTH, colour);
    screen.canvas->drawLine(x, tip, x - 2, tip + back, colour);
    screen.canvas->drawLine(x, tip, x + 2, tip + back, colour);
}

// The sign of a Sun's or Moon's event in its row, at its time; an arrow beside a rising or setting
static void draw_sign(const day_entry_t &entry, const int32_t x) {
    const bool moon = is_moon(entry);

    if (!moon && !is_sun(entry)) {
        return;
    }

    const int32_t y = moon ? MOON_ROW : SUN_ROW;

    if (moon) {
        draw_crescent(x, y);
    } else {
        draw_sun(x, y);
    }

    const bool rises = entry.what == day_entry_t::MOONRISE || entry.what == day_entry_t::SUNRISE;
    const bool sets = entry.what == day_entry_t::MOONSET || entry.what == day_entry_t::SUNSET;

    if (rises || sets) {
        draw_arrow(x + SIGN_RADIUS + 4, y, rises, moon ? MOON_COLOUR : SUN_COLOUR);
    }
}

/*
 * The header, the signs over the line, the line in the states' colours with a gap between, midnight and noon ticked,
 * the mark under it, its name and time, and the keys. A sign that comes close to another is drawn over it
 */
void DayAlmanacView::draw() {
    if (showingDetails) {
        drawDetails();
        return;
    }

    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t date = 0;
    calendar_date_of(julianDay, &year, &month, &date);
    const long offset = lround(place.longitude * 4);

    screen.clearScreen();
    screen.printf("%04lu-%02lu-%02lu UTC%c%ld:%02ld h", (unsigned long) year, (unsigned long) month,
                  (unsigned long) date, offset < 0 ? '-' : '+', labs(offset) / 60, labs(offset) % 60);

    if (!computed || stopCount == 0) {
        screen.print("\nThe ephemeris does\nnot cover the day");
        screen.update();
        return;
    }

    // Each state from its time to the next state's, a pixel short of it on each side but at the midnights
    for (uint8_t i = 0; i < entryCount; i++) {
        if (entries[i].what != day_entry_t::LIGHT) {
            continue;
        }

        uint8_t next = (uint8_t) (i + 1);

        while (next < entryCount && entries[next].what != day_entry_t::LIGHT) {
            next++;
        }

        const int32_t left = line_x(day, entries[i].julianDate);
        const int32_t right = next < entryCount ? line_x(day, entries[next].julianDate) - 1 : LINE_LEFT + LINE_WIDTH;
        const int32_t inner = left == LINE_LEFT ? left : left + 1;

        if (right > inner) {
            screen.canvas->fillRect(inner, LINE_TOP, right - inner, LINE_HEIGHT, LIGHT_COLOURS[entries[i].light]);
        }
    }

    for (uint8_t i = 0; i < entryCount; i++) {
        const int32_t x = line_x(day, entries[i].julianDate);
        const bool ticked = entries[i].what == day_entry_t::MIDNIGHT || entries[i].what == day_entry_t::SUN_NOON;

        if (ticked) {
            screen.canvas->drawFastVLine(x, LINE_TOP - TICK_OVER, LINE_HEIGHT + 2 * TICK_OVER, TFT_WHITE);
        }

        draw_sign(entries[i], x);
    }

    const day_entry_t &marked = entries[stops[stop]];
    const int32_t x = line_x(day, marked.julianDate);
    screen.canvas->fillTriangle(x, MARK_TOP, x - MARK_HALF_WIDTH, MARK_TOP + MARK_HEIGHT, x + MARK_HALF_WIDTH,
                                MARK_TOP + MARK_HEIGHT, TFT_WHITE);

    char time[16];
    char label[48];
    format_time(time, sizeof(time), marked.julianDate, julianDay);
    snprintf(label, sizeof(label), "%s %s UTC", stop_name(marked), time);

    // Without UTC if it does not fit: the header has it
    const size_t length = strlen(label);
    label[length > LINE_CHARACTERS ? length - 4 : length] = 0;
    screen.canvas->setCursor(0, LABEL_TOP);
    screen.print(label);
    screen.printBottomCorners("1: Planning", has_details(marked) ? "0: Details" : "");
    screen.update();
}


// The sextant altitude at a meridian passage, in degrees and minutes, or below the horizon
static void format_altitude(char *text, const size_t size, const day_event_t &event) {
    if (isnan(event.altitude)) {
        snprintf(text, size, "Below the horizon");
        return;
    }

    const long minutes = lround(rad2deg(event.altitude) * 60);
    snprintf(text, size, "Hs %s%ld°%02ld'", minutes < 0 ? "-" : "", labs(minutes) / 60, labs(minutes) % 60);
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

/*
 * The mark's event to the second, and its angle: the azimuth of a rising or setting, the sextant altitude of a passage
 * for the height of eye. The Moon's with its phase, drawn north up, east to the left. Esc, Enter or 0 go back, 1 plans
 */
void DayAlmanacView::drawDetails() {
    const day_entry_t &marked = entries[stops[stop]];
    const day_event_t &event = *marked.event;
    const timepoint_t time = time_at(event.julianDate);

    screen.clearScreen();
    screen.printf("%s\n%04lu-%02lu-%02lu\n%02lu:%02lu:%02lu UTC\n", stop_name(marked), (unsigned long) time.year,
                  (unsigned long) time.month, (unsigned long) time.day, (unsigned long) time.hour,
                  (unsigned long) time.minute, (unsigned long) time.second);

    if (marked.what == day_entry_t::SUN_NOON || marked.what == day_entry_t::MOON_NOON) {
        char altitude[24];
        format_altitude(altitude, sizeof(altitude), event);
        screen.printf("%s\n", altitude);

        if (!isnan(event.altitude)) {
            screen.printf("Eye %.1f m", Persistence.getHeightOfEye());
        }
    } else {
        screen.printf("Azimuth %03ld°", (long) fmod(round(rad2deg(event.azimuth)) + 360, 360));
    }

    if (is_moon(marked)) {
        screen.printf("\n%.0f%% lit, %s", day.moonLit * 100, day.moonWaxing ? "waxing" : "waning");
        draw_phase(day.moonLit, day.moonWaxing);
    }

    screen.printBottomCorners("1: Planning", "");
    screen.update();
}
