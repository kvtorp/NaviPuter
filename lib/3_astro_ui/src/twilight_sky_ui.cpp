#include "stars_ui.h"
#include <angles.h>
#include <device_clock.h>
#include <logging.h>
#include <observation_plan.h>
#include <stars_calc.h>

// Kept off the stack: the chart of the date
static twilight_sky_t sky;

/*
 * The sausage, under a line for the date: the sky cut in orange peels, the great circles through the Sun and the
 * antisun, each the vertical through the Sun of an observer at sunset (twilight_sky.h). The block in the middle: across,
 * the sunset zeniths, from where the sunsets stop in the south on the left to where they stop in the north on the
 * right; down each column, that observer's vertical through the Sun, the point opposite the sunset at the top, the
 * zenith on the middle line, the sunset at the bottom. The caps: the planispheres of the observers at the ends, beyond
 * their verticals through the Sun, the antisun's side up: each the half of its sky the block does not hold. Together
 * the whole sky, each star in one place. All 5 degrees above the horizon and up, at one scale throughout
 */
static constexpr double REACH = 85;                 // Degrees from the zenith: 5 above the horizon
static constexpr int32_t RADIUS = 54;               // Pixels: the reach, in the block and the caps
static constexpr double SCALE = RADIUS / REACH;     // Pixels a degree
static constexpr int32_t MIDDLE_Y = 20 + RADIUS;
static constexpr int32_t BLOCK_WIDTH = 114;         // 180 degrees along the zeniths
static constexpr int32_t BLOCK_LEFT = (240 - BLOCK_WIDTH) / 2;
static constexpr int32_t BLOCK_RIGHT = BLOCK_LEFT + BLOCK_WIDTH;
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

// The three parts of the chart: each direction is in one
typedef enum { BLOCK, SOUTH_CAP, NORTH_CAP } chart_part_t;

// A cap: centred on its end of the zeniths, the antisun up, out from the block; false beyond the reach
static bool cap_point(const Vector3D &direction, const chart_part_t cap, int32_t *x, int32_t *y) {
    const Vector3D zenith = peel_end(sky, cap == NORTH_CAP);
    const double cosine = dot(direction, zenith);
    const double fromZenith = rad2deg(acos(cosine > 1 ? 1 : cosine < -1 ? -1 : cosine));

    if (fromZenith > REACH) {
        return false;
    }

    // Up towards the antisun; out, away from the block, is east at both ends
    const Vector3D up = unit(sky.antisun - dot(sky.antisun, zenith) * zenith);
    const Vector3D across = direction - dot(direction, zenith) * zenith;
    const double length = norm(across);
    const double upwards = length > 0 ? dot(across, up) / length : 0;
    const double outwards = length > 0 ? dot(across, sky.east) / length : 0;
    const int32_t centre = cap == NORTH_CAP ? BLOCK_RIGHT : BLOCK_LEFT;
    const int32_t sideways = (int32_t) lround(fromZenith * outwards * SCALE);

    *x = cap == NORTH_CAP ? centre + sideways : centre - sideways;
    *y = MIDDLE_Y - (int32_t) lround(fromZenith * upwards * SCALE);
    return true;
}

// Where a direction is on the chart: the block if its peel holds a sunset zenith, else the cap that reaches it
static bool chart_point(const Vector3D &direction, chart_part_t *part, int32_t *x, int32_t *y) {
    double along = 0;
    double above = 0;
    peel_coordinates(sky, direction, &along, &above);

    if (along >= 0) {
        *part = BLOCK;
        *x = BLOCK_RIGHT - (int32_t) lround(rad2deg(along) * SCALE);
        *y = MIDDLE_Y - (int32_t) lround(rad2deg(above) * SCALE);
        return fabs(rad2deg(above)) <= REACH;
    }

    *part = NORTH_CAP;

    if (cap_point(direction, NORTH_CAP, x, y)) {
        return true;
    }

    *part = SOUTH_CAP;
    return cap_point(direction, SOUTH_CAP, x, y);
}

/*
 * The block's edges and the caps' half circles, 5 degrees above the horizons; the zeniths' line through the middle,
 * and the stadium around it at 45 degrees; the latitudes ticked on the edges where their sunset zeniths are, the
 * equator longer
 */
static void draw_outline() {
    const int32_t halfway = (int32_t) lround(45 * SCALE);
    screen.canvas->drawFastHLine(BLOCK_LEFT, MIDDLE_Y, BLOCK_WIDTH, ZENITH_COLOUR);
    screen.canvas->drawFastHLine(BLOCK_LEFT, MIDDLE_Y - halfway, BLOCK_WIDTH, ZENITH_COLOUR);
    screen.canvas->drawFastHLine(BLOCK_LEFT, MIDDLE_Y + halfway, BLOCK_WIDTH, ZENITH_COLOUR);
    screen.canvas->drawFastHLine(BLOCK_LEFT, MIDDLE_Y - RADIUS, BLOCK_WIDTH, OUTLINE_COLOUR);
    screen.canvas->drawFastHLine(BLOCK_LEFT, MIDDLE_Y + RADIUS, BLOCK_WIDTH, OUTLINE_COLOUR);

    for (int32_t degree = -90; degree <= 90; degree++) {
        const double angle = deg2rad(degree);
        const int32_t across = (int32_t) lround(RADIUS * cos(angle));
        const int32_t down = (int32_t) lround(RADIUS * sin(angle));
        screen.canvas->drawPixel(BLOCK_RIGHT + across, MIDDLE_Y + down, OUTLINE_COLOUR);
        screen.canvas->drawPixel(BLOCK_LEFT - across, MIDDLE_Y + down, OUTLINE_COLOUR);
    }

    // The stadium: 45 degrees from the zenith, half way up, in the caps as in the block
    for (int32_t degree = -90; degree <= 90; degree += 2) {
        const double angle = deg2rad(degree);
        const int32_t across = (int32_t) lround(halfway * cos(angle));
        const int32_t down = (int32_t) lround(halfway * sin(angle));
        screen.canvas->drawPixel(BLOCK_RIGHT + across, MIDDLE_Y + down, ZENITH_COLOUR);
        screen.canvas->drawPixel(BLOCK_LEFT - across, MIDDLE_Y + down, ZENITH_COLOUR);
    }

    for (const int8_t latitude : LATITUDE_TICKS) {
        Vector3D zenith = {};
        double along = 0;
        double above = 0;

        if (!sunset_zenith(sky, deg2rad(latitude), &zenith)) {
            continue;
        }

        peel_coordinates(sky, zenith, &along, &above);
        const int32_t x = BLOCK_RIGHT - (int32_t) lround(rad2deg(along) * SCALE);
        const int32_t length = latitude == 0 ? 6 : 3;
        screen.canvas->drawFastVLine(x, MIDDLE_Y - RADIUS, length, OUTLINE_COLOUR);
        screen.canvas->drawFastVLine(x, MIDDLE_Y + RADIUS - length + 1, length, OUTLINE_COLOUR);
    }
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
