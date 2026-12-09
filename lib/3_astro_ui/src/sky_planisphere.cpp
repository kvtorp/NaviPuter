#include "stars_ui.h"
#include <angles.h>
#include <observation_plan.h>
#include <persistence.h>
#include <math.h>

// Kept off the stack; drawn from as the bodies are placed
static planned_body_t skyBodies[SKY_MAX_BODIES];

static constexpr uint16_t SKY_LOW_COLOUR = 0x7800;      // Dark red: 0 to 5 degrees, where the sights are poor
static constexpr uint16_t SKY_CIRCLE_COLOUR = TFT_DARKGREY;
static constexpr uint16_t SKY_BODY_COLOUR = TFT_WHITE;
static constexpr double SKY_LOW_ALTITUDE = 5;           // Degrees
static constexpr double SKY_MIDDLE_ALTITUDE = 45;
static constexpr int32_t SKY_MARK = 2;                  // Pixels from the centre of a mark to its edge

// The circle of the horizon: its centre, and its radii across and down, which differ as the pixels are not square
typedef struct sky_frame_t {
    int32_t centreX;
    int32_t centreY;
    double radiusDown;
    double radiusAcross;
} sky_frame_t;

static sky_frame_t frame;

// The radius of an altitude, as a part of the horizon's: the zenith 0, the horizon 1
static double radius_of(const double altitudeDegrees) {
    return (90 - altitudeDegrees) / 90;
}

static void draw_altitude_circle(const double altitudeDegrees, const uint16_t colour) {
    const double r = radius_of(altitudeDegrees);
    screen.canvas->drawEllipse(frame.centreX, frame.centreY, (int32_t) lround(r * frame.radiusAcross),
                               (int32_t) lround(r * frame.radiusDown), colour);
}

static void draw_frame() {
    screen.canvas->fillEllipse(frame.centreX, frame.centreY, (int32_t) lround(frame.radiusAcross),
                               (int32_t) lround(frame.radiusDown), SKY_LOW_COLOUR);

    const double inner = radius_of(SKY_LOW_ALTITUDE);
    screen.canvas->fillEllipse(frame.centreX, frame.centreY, (int32_t) lround(inner * frame.radiusAcross),
                               (int32_t) lround(inner * frame.radiusDown), TFT_BLACK);

    draw_altitude_circle(0, SKY_CIRCLE_COLOUR);
    draw_altitude_circle(SKY_MIDDLE_ALTITUDE, SKY_CIRCLE_COLOUR);
}

// North up, east left: azimuth runs anticlockwise, as the sky seen from below
static void draw_body(const planned_body_t &body, void *context) {
    const double r = radius_of(rad2deg(body.altitude));
    const int32_t x = frame.centreX - (int32_t) lround(r * frame.radiusAcross * sin(body.azimuth));
    const int32_t y = frame.centreY - (int32_t) lround(r * frame.radiusDown * cos(body.azimuth));

    switch (body.body) {
        case SOLAR_SUN:
            screen.canvas->fillCircle(x, y, SKY_MARK + 1, SKY_BODY_COLOUR);
            break;
        case SOLAR_MOON:
            screen.canvas->drawCircle(x, y, SKY_MARK + 1, SKY_BODY_COLOUR);
            break;
        default:
            if (IS_STAR(body.body)) {
                screen.canvas->drawFastHLine(x - SKY_MARK, y, 2 * SKY_MARK + 1, SKY_BODY_COLOUR);
                screen.canvas->drawFastVLine(x, y - SKY_MARK, 2 * SKY_MARK + 1, SKY_BODY_COLOUR);
                break;
            }

            screen.canvas->fillRect(x - 1, y - 1, 3, 3, SKY_BODY_COLOUR);
            break;
    }

    screen.canvas->pushSprite(0, 0);
}

void SkyPlanisphere::enter() {
    const bool opened = observationPlan.begin();
    const plan_situation_t situation = opened ? observationPlan.situation() : plan_situation_t();
    observationPlan.end();

    if (!situation.known) {
        screen.message.show(parent, opened ? "The plan has no\ntime and place" : "No plan\nMake one in New");
        return;
    }

    screen.clearFullScreen();
    const int32_t width = screen.canvas->width();
    const int32_t height = screen.canvas->height();
    frame.radiusDown = (height - 1) / 2.0;
    frame.radiusAcross = frame.radiusDown * PIXEL_ASPECT;
    frame.centreX = width / 2;
    frame.centreY = (height - 1) / 2;

    draw_frame();
    screen.printf("%02lu:%02lu\n", (unsigned long) situation.time.hour, (unsigned long) situation.time.minute);
    screen.updateFullScreen();

    const uint32_t count = list_bodies_above_horizon(situation, Persistence.getHeightOfEye(), skyBodies,
                                                     SKY_MAX_BODIES, draw_body, nullptr);

    screen.canvas->setCursor(0, height - screen.canvas->fontHeight());
    screen.printf("%lu", (unsigned long) count);
    screen.updateFullScreen();
}

void SkyPlanisphere::notifyAnyKey() {
    screen.restoreLayout();
    leave();
}
