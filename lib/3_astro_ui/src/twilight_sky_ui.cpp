#include "stars_ui.h"
#include <angles.h>
#include <device_clock.h>
#include <logging.h>
#include <observation_plan.h>
#include <stars_calc.h>

// Kept off the stack: the chart of the date
static twilight_sky_t sky;

/*
 * The whole display, the antisun at its middle; degrees from it to pixels, across and down. The ring at 81 degrees,
 * mid-twilight, fills the width; down, the sky reaches 110 degrees out, past the ring towards the Sun's glow
 */
static constexpr int32_t CENTRE_X = 120;
static constexpr int32_t CENTRE_Y = 67;
static constexpr float ACROSS = 1.35f;
static constexpr float DOWN = 0.6f;
static constexpr float FARTHEST = 140;          // Degrees from the antisun: beyond it, nothing is on the display

static constexpr float RING_INNER = 72;         // The Sun 18 degrees down
static constexpr float RING_OUTER = 90;         // At the horizon
static constexpr float RING_MIDDLE = 81;
static constexpr double TIME_LIMIT = 90;        // Minutes after sunset or before sunrise

// Twilight by depth, dimmed to stay behind the stars: civil, nautical, astronomical
static constexpr uint16_t rgb565(const uint8_t red, const uint8_t green, const uint8_t blue) {
    return (uint16_t) (((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3));
}

static constexpr uint16_t TWILIGHT_COLOURS[] = { rgb565(62, 84, 124), rgb565(32, 48, 104), rgb565(18, 26, 72) };
static constexpr uint16_t ASTERISM_COLOUR = 0x39E7;
static constexpr uint16_t BODY_COLOUR = TFT_WHITE;
static constexpr uint16_t MOON_COLOUR = TFT_LIGHTGREY;
static constexpr uint16_t LABEL_COLOUR = TFT_DARKGREY;
static constexpr int32_t MARK = 2;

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

// A direction to the display: false if too far from the antisun to be on it
static bool chart_point(const Vector3D &direction, int32_t *x, int32_t *y) {
    const double cosine = dot(direction, sky.antisun);
    const float out = (float) rad2deg(acos(cosine > 1 ? 1 : cosine < -1 ? -1 : cosine));

    if (out > FARTHEST) {
        return false;
    }

    const float around = (float) atan2(dot(direction, sky.east), dot(direction, sky.north));
    *x = CENTRE_X + (int32_t) lroundf(out * cosf(around) * ACROSS);
    *y = CENTRE_Y - (int32_t) lroundf(out * sinf(around) * DOWN);
    return true;
}

/*
 * Each pixel of the ring back to the sky: its zenith's latitude and the Sun's depth there; shaded by depth if within
 * the polar circles and the time limit of sunset or sunrise
 */
static void draw_twilight() {
    for (int32_t y = 0; y < screen.canvas->height(); y++) {
        for (int32_t x = 0; x < screen.canvas->width(); x++) {
            const float across = (float) (x - CENTRE_X) / ACROSS;
            const float up = (float) (CENTRE_Y - y) / DOWN;
            const float out = sqrtf(across * across + up * up);

            if (out < RING_INNER || out > RING_OUTER) {
                continue;
            }

            const double radians = deg2rad(out);
            const Vector3D zenith = cos(radians) * sky.antisun +
                                    sin(radians) * ((across / out) * sky.north + (up / out) * sky.east);
            const double latitude = asin(dot(zenith, sky.pole));
            const double depth = RING_OUTER - out;
            const double minutes = twilight_minutes(sky, latitude, deg2rad(depth));

            if (fabs(latitude) > POLAR_CIRCLE || isnan(minutes) || minutes > TIME_LIMIT) {
                continue;
            }

            screen.canvas->drawPixel(x, y, TWILIGHT_COLOURS[depth < 6 ? 0 : depth < 12 ? 1 : 2]);
        }
    }
}

/*
 * The latitudes on the ring at mid-twilight: the morning's and the evening's at one latitude mirrored, so one across,
 * ticked on both and named on the middle line
 */
static void draw_latitudes() {
    const double out = deg2rad(RING_MIDDLE);
    screen.canvas->setTextColor(LABEL_COLOUR, TFT_BLACK);
    screen.canvas->setTextDatum(textdatum_t::middle_center);

    for (const int8_t latitude : LATITUDE_TICKS) {
        const double cosine = (sin(deg2rad(latitude)) + cos(out) * sin(sky.sunDeclination)) /
                              (sin(out) * cos(sky.sunDeclination));

        if (cosine < -1 || cosine > 1) {
            continue;
        }

        const double around = acos(cosine);
        const int32_t x = CENTRE_X + (int32_t) lround(RING_MIDDLE * cosine * ACROSS);
        const int32_t rise = (int32_t) lround(RING_MIDDLE * sin(around) * DOWN);
        screen.canvas->drawFastVLine(x, CENTRE_Y - rise - 3, 7, LABEL_COLOUR);
        screen.canvas->drawFastVLine(x, CENTRE_Y + rise - 3, 7, LABEL_COLOUR);

        char name[8];
        snprintf(name, sizeof(name), "%d%s", abs(latitude), latitude > 0 ? "N" : latitude < 0 ? "S" : "");
        screen.canvas->drawString(name, x, CENTRE_Y);
    }

    screen.canvas->setTextDatum(textdatum_t::top_left);
    screen.canvas->setTextColor(TFT_WHITE, TFT_BLACK);
}

static void draw_asterism_piece(const float from[3], const float to[3], void *context) {
    const Vector3D start = { from[0], from[1], from[2] };
    const Vector3D end = { to[0], to[1], to[2] };
    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t x2 = 0;
    int32_t y2 = 0;

    if (chart_point(start, &x1, &y1) && chart_point(end, &x2, &y2)) {
        screen.canvas->drawLine(x1, y1, x2, y2, ASTERISM_COLOUR);
    }
}

// The Moon's day: a line through its hours, a ring at 0h UTC, a dot every 6 hours after
static void draw_moon_path() {
    int32_t lastX = 0;
    int32_t lastY = 0;
    bool last = false;

    for (uint8_t hour = 0; hour <= TWILIGHT_MOON_HOURS; hour++) {
        int32_t x = 0;
        int32_t y = 0;
        const bool shown = chart_point(sky.moon[hour], &x, &y);

        if (shown && last) {
            screen.canvas->drawLine(lastX, lastY, x, y, MOON_COLOUR);
        }

        if (shown && hour == 0) {
            screen.canvas->drawCircle(x, y, MARK + 1, MOON_COLOUR);
        } else if (shown && hour % 6 == 0) {
            screen.canvas->fillCircle(x, y, 1, MOON_COLOUR);
        }

        lastX = x;
        lastY = y;
        last = shown;
    }
}

// Stars as crosses, planets as filled squares, as on the planisphere
static void draw_bodies() {
    for (uint32_t n = 0; n < sky.bodyCount; n++) {
        int32_t x = 0;
        int32_t y = 0;

        if (!chart_point(sky.bodies[n].direction, &x, &y)) {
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

    if (!computed) {
        screen.printf("%04lu-%02lu-%02lu\nThe ephemeris does\nnot cover the day", (unsigned long) year,
                      (unsigned long) month, (unsigned long) day);
        screen.updateFullScreen();
        return;
    }

    const unsigned long started = millis();
    draw_twilight();
    draw_latitudes();
    trace_asterism_lines(draw_asterism_piece, nullptr);

    if (sky.moonFound) {
        draw_moon_path();
    }

    draw_bodies();

    char date[16];
    snprintf(date, sizeof(date), "%04lu-%02lu-%02lu", (unsigned long) year, (unsigned long) month,
             (unsigned long) day);
    screen.print(date);
    screen.canvas->setTextDatum(textdatum_t::top_right);
    screen.canvas->drawString("Dawn", screen.canvas->width() - 1, 0);
    screen.canvas->setTextDatum(textdatum_t::bottom_right);
    screen.canvas->drawString("Dusk", screen.canvas->width() - 1, screen.canvas->height() - 1);
    screen.canvas->setTextDatum(textdatum_t::top_left);
    LOG_STATUS("Twilight sky drawn in %lu ms", millis() - started);
    screen.updateFullScreen();
}
