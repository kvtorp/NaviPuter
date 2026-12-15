#include "stars_ui.h"
#include "jupiter_image.h"
#include <device_clock.h>
#include <logging.h>
#include <stars_calc.h>

// Past an eclipse, to find the next: longer than two copies of the calendar differ by, shorter than any two eclipses
// the navigator could tell apart
static constexpr double JUST_AFTER = 0.1 / 86400;


// ************** The list

void EclipseList::enter() {
    timepoint_t now = get_now();
    compute_julian_date(&now);

    marked = 0;
    count = 0;

    eclipseCalendar.begin();
    bool found = eclipseCalendar.next(now.julianDate, &shown[0]);

    while (found) {
        count++;
        found = count < ECLIPSE_LINES && eclipseCalendar.next(shown[count - 1].julianDate + JUST_AFTER, &shown[count]);
    }

    eclipseCalendar.end();

    if (count == 0) {
        snprintf(text, sizeof(text), "No eclipses known\nfrom %04lu-%02lu-%02lu", (unsigned long) now.year,
                 (unsigned long) now.month, (unsigned long) now.day);
        screen.message.show(parent, text);
        return;
    }

    draw();
}

// Back from the page of one eclipse: the list as it was
void EclipseList::resume() {
    draw();
}

// The arrow keys, unshifted, to the eclipse before or after; - and = a screen of them. Where the calendar ends, they
// stop
bool EclipseList::notifyCharacter(const char c) {
    const int32_t step = arrow_step(c) + page_step(c) * ECLIPSE_LINES;

    for (int32_t n = 0; n < step; n++) {
        stepOn();
    }

    for (int32_t n = 0; n > step; n--) {
        stepBack();
    }

    if (step != 0) {
        draw();
    }

    return false;
}

void EclipseList::notifyEnter() {
    view.eclipse = shown[marked];
    view.open(this);
}

void EclipseList::stepOn() {
    if (marked + 1 < count) {
        marked++;
        return;
    }

    eclipse_t following;
    const bool found = eclipseCalendar.next(shown[marked].julianDate + JUST_AFTER, &following);

    if (!found) {
        return;
    }

    memmove(&shown[0], &shown[1], (count - 1) * sizeof(shown[0]));
    shown[count - 1] = following;
}

void EclipseList::stepBack() {
    if (marked > 0) {
        marked--;
        return;
    }

    eclipse_t preceding;
    const bool found = eclipseCalendar.previous(shown[0].julianDate - JUST_AFTER, &preceding);

    if (!found) {
        return;
    }

    count = count < ECLIPSE_LINES ? count + 1 : count;
    memmove(&shown[1], &shown[0], (count - 1) * sizeof(shown[0]));
    shown[0] = preceding;
}

void EclipseList::draw() {
    screen.clearScreen();
    screen.println("Jupiter's moons, UTC");

    for (uint8_t line = 0; line < count; line++) {
        const timepoint_t &time = shown[line].time;

        screen.printf("%s%04lu-%02lu-%02lu %02lu:%02lu %.4s%s", line == marked ? "▶" : " ", (unsigned long) time.year,
                      (unsigned long) time.month, (unsigned long) time.day, (unsigned long) time.hour,
                      (unsigned long) time.minute, jupiter_moon_name(shown[line].moon), line + 1 < count ? "\n" : "");
    }

    screen.update();
}


// ************** One eclipse

// Pixels: the planet's middle, the first place beside it, and the places from each other
static constexpr int32_t PLANET_X = 120;
static constexpr int32_t PLANET_Y = 88;
static constexpr int32_t FIRST_PLACE = 43;
static constexpr int32_t PLACE_STEP = 22;

static constexpr int32_t DOT_RADIUS = 3;
static constexpr int32_t ECLIPSED_RADIUS = 5;

// The arrow under the moon eclipsed: its first line below the moon's middle, its size
static constexpr int32_t ARROW_BELOW = 12;
static constexpr int32_t ARROW_HALF_WIDTH = 6;
static constexpr int32_t ARROW_HEIGHT = 9;

static constexpr uint16_t DOT_COLOUR = TFT_WHITE;
static constexpr uint16_t ECLIPSED_COLOUR = TFT_GREEN;
static constexpr uint16_t SIDE_COLOUR = TFT_LIGHTGREY;

// Across the display of a place of the map, 0 the farthest east and leftmost, 7 the farthest west
static int32_t place_x(const uint8_t place) {
    const bool east = place < ECLIPSE_MAP_SIDE;
    const int32_t out = east ? ECLIPSE_MAP_SIDE - 1 - place : place - ECLIPSE_MAP_SIDE;

    return PLANET_X + (east ? -1 : 1) * (FIRST_PLACE + PLACE_STEP * out);
}

// Going out: there now, an arrow down, into the dark. Coming back: a ring where it will be, an arrow up
static void draw_eclipsed(const int32_t x, const bool reappears) {
    const int32_t across = (int32_t) lround(ECLIPSED_RADIUS * PIXEL_ASPECT);
    const int32_t top = PLANET_Y + ARROW_BELOW;
    const int32_t point = reappears ? top : top + ARROW_HEIGHT;
    const int32_t base = reappears ? top + ARROW_HEIGHT : top;

    if (reappears) {
        screen.canvas->drawEllipse(x, PLANET_Y, across, ECLIPSED_RADIUS, ECLIPSED_COLOUR);
    } else {
        screen.canvas->fillEllipse(x, PLANET_Y, across, ECLIPSED_RADIUS, ECLIPSED_COLOUR);
    }

    screen.canvas->fillTriangle(x, point, x - ARROW_HALF_WIDTH, base, x + ARROW_HALF_WIDTH, base, ECLIPSED_COLOUR);
}

void EclipseView::enter() {
    const timepoint_t &time = eclipse.time;
    const uint8_t lit = eclipse.before | eclipse.after;
    const uint8_t changed = eclipse.before ^ eclipse.after;

    screen.clearFullScreen();
    screen.printf("%s %s\n", jupiter_moon_name(eclipse.moon), eclipse.reappears ? "comes back" : "goes out");
    screen.printf("%04lu-%02lu-%02lu %02lu:%02lu:%02lu UTC", (unsigned long) time.year, (unsigned long) time.month,
                  (unsigned long) time.day, (unsigned long) time.hour, (unsigned long) time.minute,
                  (unsigned long) time.second);

    screen.canvas->pushImage(PLANET_X - JUPITER_WIDTH / 2, PLANET_Y - JUPITER_HEIGHT / 2, JUPITER_WIDTH,
                             JUPITER_HEIGHT, JUPITER_PIXELS);

    char map[2 * ECLIPSE_MAP_SIDE + 1] = {};

    for (uint8_t place = 0; place < 2 * ECLIPSE_MAP_SIDE; place++) {
        const uint8_t bit = 0x80 >> place;
        const bool eclipsed = (changed & bit) != 0;
        const bool there = (lit & bit) != 0;
        map[place] = eclipsed ? 'X' : there ? '.' : ' ';

        if (eclipsed) {
            draw_eclipsed(place_x(place), eclipse.reappears);
        } else if (there) {
            screen.canvas->fillEllipse(place_x(place), PLANET_Y, DOT_RADIUS, DOT_RADIUS, DOT_COLOUR);
        }
    }

    // Which way round: as the sky is seen with north up
    screen.canvas->setTextColor(SIDE_COLOUR);
    screen.canvas->setTextDatum(textdatum_t::bottom_left);
    screen.canvas->drawString("E", 0, screen.canvas->height() - 1);
    screen.canvas->setTextDatum(textdatum_t::bottom_right);
    screen.canvas->drawString("W", screen.canvas->width() - 1, screen.canvas->height() - 1);
    screen.canvas->setTextDatum(textdatum_t::top_left);
    screen.canvas->setTextColor(TFT_WHITE, TFT_BLACK);

    screen.updateFullScreen();
    LOG_STATUS("Eclipse shown, east to west, X the moon eclipsed: |%.4s(Jupiter)%.4s|", map, map + ECLIPSE_MAP_SIDE);
}

void EclipseView::leaveView() {
    screen.restoreLayout();
    leave();
}
