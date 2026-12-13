#include "stars_ui.h"
#include <angles.h>
#include <device_clock.h>
#include <logging.h>
#include <observation_plan.h>
#include <stars_calc.h>

// Kept off the stack: the chart of the date
static twilight_sky_t sky;

/*
 * The sausage, under a line for the date. The caps: the halves towards the poles of the planispheres of the observers
 * at 65 south and north at their sunsets, beyond their east-zenith-west circles, undistorted; their zeniths on the
 * block's ends, south to the left and north to the right, east up. The block in the middle, the rest: across, the
 * declinations from 65 south to 65 north; down, the sky of the observer at that latitude at sunset, from the east
 * horizon at the top through the zenith on the middle line to the west horizon at the bottom. Each star in one place,
 * the asterisms straight between them
 */
static constexpr double EDGE = 65;                  // Degrees of latitude: the block's ends, the caps' observers
static constexpr int32_t RADIUS = 54;               // Pixels: 90 degrees from the zenith, in the block and the caps
static constexpr int32_t MIDDLE_Y = 20 + RADIUS;
static constexpr int32_t BLOCK_LEFT = 2 + RADIUS;
static constexpr int32_t BLOCK_WIDTH = 128;
static constexpr int32_t BLOCK_RIGHT = BLOCK_LEFT + BLOCK_WIDTH;
static constexpr double DOWN = RADIUS / 90.0;       // Pixels a degree from the zenith
static constexpr double ACROSS = BLOCK_WIDTH / (2 * EDGE);     // Pixels a degree of declination
static constexpr int32_t LONGEST_JUMP = 16;         // Pixels: a line from one part to another, longer, is left out

static constexpr uint16_t OUTLINE_COLOUR = TFT_DARKGREY;
static constexpr uint16_t ZENITH_COLOUR = 0x2945;   // A dark grey: the zeniths' line, a background
static constexpr uint16_t ASTERISM_COLOUR = 0x7C76;  // A blue grey, (120, 140, 180): the figures carry the chart
static constexpr uint16_t BODY_COLOUR = TFT_WHITE;
static constexpr uint16_t MOON_COLOUR = TFT_LIGHTGREY;
static constexpr int32_t MARK = 1;                  // A star: a small cross, its brightness enough to find it

static constexpr int8_t LATITUDE_TICKS[] = { -60, -30, 0, 30, 60 };


void TwilightSky::enter() {
    const timepoint_t now = get_now();
    julianDay = julian_day_number(now.year, now.month, now.day);
    compute();
    draw();
}

void TwilightSky::compute() {
    screen.clearFullScreen();
    screen.print("Placing the stars");
    screen.updateFullScreen();

    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t day = 0;
    calendar_date_of(julianDay, &year, &month, &day);
    computed = compute_twilight_sky(year, month, day, &sky);
}

// ; and , a day back, . and / a day on
bool TwilightSky::notifyCharacter(const char c) {
    const bool back = c == ';' || c == ',';
    const bool on = c == '.' || c == '/';

    if (!back && !on) {
        return false;
    }

    julianDay += on ? 1 : -1;
    compute();
    draw();
    return false;
}

void TwilightSky::notifyEsc() {
    screen.restoreLayout();
    leave();
}

// The three parts of the chart: each direction is drawn in one
typedef enum { BLOCK, SOUTH_CAP, NORTH_CAP } chart_part_t;

/*
 * A cap: the sky of its observer at sunset, at 65 north or south, on the side of the east-zenith-west circle towards
 * the pole: a planisphere's half, undistorted. False if on the other side, or below the horizon
 */
static bool cap_point(const Vector3D &direction, const chart_part_t cap, int32_t *x, int32_t *y) {
    double altitude = 0;
    double azimuth = 0;
    const bool sets = sunset_view(sky, direction, deg2rad(cap == NORTH_CAP ? EDGE : -EDGE), &altitude, &azimuth);
    const double outwards = cap == NORTH_CAP ? cos(azimuth) : -cos(azimuth);

    if (!sets || altitude < 0 || outwards < 0) {
        return false;
    }

    // North out to the right, south out to the left; east up
    const double fromZenith = 90 - rad2deg(altitude);
    const int32_t centre = cap == NORTH_CAP ? BLOCK_RIGHT : BLOCK_LEFT;
    *x = centre + (int32_t) lround(fromZenith * cos(azimuth) * DOWN);
    *y = MIDDLE_Y - (int32_t) lround(fromZenith * sin(azimuth) * DOWN);
    return true;
}

/*
 * The block: by the declination, as the observer at that latitude sees it at sunset, east of the meridian above the
 * middle line, west below. False if beyond the block's ends, or below the horizon
 */
static bool block_point(const Vector3D &direction, int32_t *x, int32_t *y) {
    const double declination = rad2deg(declination_of(sky, direction));
    double altitude = 0;
    double azimuth = 0;

    if (fabs(declination) > EDGE) {
        return false;
    }

    const bool sets = sunset_view(sky, direction, deg2rad(declination), &altitude, &azimuth);

    if (!sets || altitude < 0) {
        return false;
    }

    const double fromZenith = 90 - rad2deg(altitude);
    const bool west = sin(azimuth) < 0;
    *x = BLOCK_LEFT + (int32_t) lround((declination + EDGE) * ACROSS);
    *y = MIDDLE_Y + (int32_t) lround((west ? fromZenith : -fromZenith) * DOWN);
    return true;
}

// Where a direction is on the chart: in its own hemisphere's cap if it falls there, else the other's, else the block
static bool chart_point(const Vector3D &direction, chart_part_t *part, int32_t *x, int32_t *y) {
    const bool northern = declination_of(sky, direction) >= 0;
    const chart_part_t near = northern ? NORTH_CAP : SOUTH_CAP;
    const chart_part_t far = northern ? SOUTH_CAP : NORTH_CAP;
    *part = near;

    if (cap_point(direction, near, x, y)) {
        return true;
    }

    *part = far;

    if (cap_point(direction, far, x, y)) {
        return true;
    }

    *part = BLOCK;
    return block_point(direction, x, y);
}

/*
 * The block's edges, the horizons east and west; the caps' half circles, their horizons; the zeniths' line through
 * the middle; the latitudes ticked on the edges, the equator longer. E, W, S and N at the horizons
 */
static void draw_outline() {
    screen.canvas->drawFastHLine(BLOCK_LEFT, MIDDLE_Y, BLOCK_WIDTH, ZENITH_COLOUR);
    screen.canvas->drawFastHLine(BLOCK_LEFT, MIDDLE_Y - RADIUS, BLOCK_WIDTH, OUTLINE_COLOUR);
    screen.canvas->drawFastHLine(BLOCK_LEFT, MIDDLE_Y + RADIUS, BLOCK_WIDTH, OUTLINE_COLOUR);

    for (int32_t degree = -90; degree <= 90; degree++) {
        const double angle = deg2rad(degree);
        const int32_t across = (int32_t) lround(RADIUS * cos(angle));
        const int32_t down = (int32_t) lround(RADIUS * sin(angle));
        screen.canvas->drawPixel(BLOCK_RIGHT + across, MIDDLE_Y + down, OUTLINE_COLOUR);
        screen.canvas->drawPixel(BLOCK_LEFT - across, MIDDLE_Y + down, OUTLINE_COLOUR);
    }

    for (const int8_t latitude : LATITUDE_TICKS) {
        const int32_t x = BLOCK_LEFT + (int32_t) lround((latitude + EDGE) * ACROSS);
        const int32_t length = latitude == 0 ? 6 : 3;
        screen.canvas->drawFastVLine(x, MIDDLE_Y - RADIUS, length, OUTLINE_COLOUR);
        screen.canvas->drawFastVLine(x, MIDDLE_Y + RADIUS - length + 1, length, OUTLINE_COLOUR);
    }

    screen.canvas->setTextColor(OUTLINE_COLOUR, TFT_BLACK);
    screen.canvas->setTextDatum(textdatum_t::top_center);
    screen.canvas->drawString("E", BLOCK_LEFT + BLOCK_WIDTH / 2, MIDDLE_Y - RADIUS + 2);
    screen.canvas->setTextDatum(textdatum_t::bottom_center);
    screen.canvas->drawString("W", BLOCK_LEFT + BLOCK_WIDTH / 2, MIDDLE_Y + RADIUS - 1);
    screen.canvas->setTextDatum(textdatum_t::middle_left);
    screen.canvas->drawString("S", BLOCK_LEFT - RADIUS + 3, MIDDLE_Y);
    screen.canvas->setTextDatum(textdatum_t::middle_right);
    screen.canvas->drawString("N", BLOCK_RIGHT + RADIUS - 2, MIDDLE_Y);
    screen.canvas->setTextDatum(textdatum_t::top_left);
    screen.canvas->setTextColor(TFT_WHITE, TFT_BLACK);
}

/*
 * A straight line between two directions, if both are on the chart: across from one part to another only if short,
 * where the parts meet
 */
static void draw_between(const Vector3D &start, const Vector3D &end, const uint16_t colour) {
    chart_part_t part1 = BLOCK;
    chart_part_t part2 = BLOCK;
    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t x2 = 0;
    int32_t y2 = 0;

    if (!chart_point(start, &part1, &x1, &y1) || !chart_point(end, &part2, &x2, &y2)) {
        return;
    }

    if (part1 != part2 && (abs(x2 - x1) > LONGEST_JUMP || abs(y2 - y1) > LONGEST_JUMP)) {
        return;
    }

    screen.canvas->drawLine(x1, y1, x2, y2, colour);
}

static void draw_asterism_line(const float from[3], const float to[3], void *context) {
    draw_between({ from[0], from[1], from[2] }, { to[0], to[1], to[2] }, ASTERISM_COLOUR);
}

// The Moon's day: a line through its hours, a ring at 0h UTC, a dot every 6 hours after
static void draw_moon_path() {
    for (uint8_t hour = 0; hour <= TWILIGHT_MOON_HOURS; hour++) {
        if (hour > 0) {
            draw_between(sky.moon[hour - 1], sky.moon[hour], MOON_COLOUR);
        }

        chart_part_t part = BLOCK;
        int32_t x = 0;
        int32_t y = 0;

        if (!chart_point(sky.moon[hour], &part, &x, &y)) {
            continue;
        }

        if (hour == 0) {
            screen.canvas->drawCircle(x, y, 3, MOON_COLOUR);
        } else if (hour % 6 == 0) {
            screen.canvas->fillCircle(x, y, 1, MOON_COLOUR);
        }
    }
}

// Stars as crosses, planets as filled squares, as on the planisphere
static void draw_bodies() {
    for (uint32_t n = 0; n < sky.bodyCount; n++) {
        chart_part_t part = BLOCK;
        int32_t x = 0;
        int32_t y = 0;

        if (!chart_point(sky.bodies[n].direction, &part, &x, &y)) {
            continue;
        }

        if (IS_STAR(sky.bodies[n].body)) {
            screen.canvas->drawFastHLine(x - MARK, y, 2 * MARK + 1, BODY_COLOUR);
            screen.canvas->drawFastVLine(x, y - MARK, 2 * MARK + 1, BODY_COLOUR);
            continue;
        }

        screen.canvas->fillRect(x - 1, y - 1, 3, 3, BODY_COLOUR);
    }
}

void TwilightSky::draw() {
    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t day = 0;
    calendar_date_of(julianDay, &year, &month, &day);

    screen.clearFullScreen();
    screen.printf("%04lu-%02lu-%02lu sunset", (unsigned long) year, (unsigned long) month, (unsigned long) day);

    if (!computed) {
        screen.print("\nThe ephemeris does\nnot cover the day");
        screen.updateFullScreen();
        return;
    }

    const unsigned long started = millis();
    draw_outline();
    trace_asterism_lines(draw_asterism_line, nullptr);

    if (sky.moonFound) {
        draw_moon_path();
    }

    draw_bodies();
    LOG_STATUS("Twilight sky drawn in %lu ms", millis() - started);
    screen.updateFullScreen();
}
