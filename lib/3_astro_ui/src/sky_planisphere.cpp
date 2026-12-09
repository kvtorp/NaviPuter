#include "stars_ui.h"
#include <angles.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <navi_font.h>
#include <observation_plan.h>
#include <persistence.h>
#include <math.h>

// Kept off the stack: the bodies above the horizon, by azimuth, and which bodies are in the plan
static planned_body_t skyBodies[SKY_MAX_BODIES];
static bool planned[256] = {};

static constexpr uint16_t SKY_LOW_COLOUR = 0x7800;      // Dark red: 0 to 5 degrees, where the sights are poor
static constexpr uint16_t SKY_CIRCLE_COLOUR = TFT_DARKGREY;
static constexpr uint16_t SKY_BODY_COLOUR = TFT_WHITE;
static constexpr uint16_t SKY_PLANNED_COLOUR = TFT_GREEN;
static constexpr uint16_t SKY_MARK_COLOUR = 0x5D7F;     // A light blue, brighter than the plot's
static constexpr double SKY_LOW_ALTITUDE = 5;           // Degrees
static constexpr double SKY_MIDDLE_ALTITUDE = 45;
static constexpr int32_t SKY_MARK = 2;                  // Pixels from the centre of a mark to its edge
static constexpr int32_t SKY_OUTLINE = SKY_MARK + 4;    // The radius of the blue outline

// The name, written in a sprite of its own and turned upright onto the canvas: room for the longest name. Allocated
// once, as the canvas is, so that a fragmented heap cannot leave it out later
static constexpr int32_t NAME_WIDTH = 170;
static constexpr int32_t NAME_HEIGHT = 20;
static M5Canvas nameSprite;
static bool nameReady = false;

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

// The rings, and N inside the top, under the bodies so that none is hidden by it
static void draw_frame() {
    screen.canvas->fillEllipse(frame.centreX, frame.centreY, (int32_t) lround(frame.radiusAcross),
                               (int32_t) lround(frame.radiusDown), SKY_LOW_COLOUR);

    const double inner = radius_of(SKY_LOW_ALTITUDE);
    screen.canvas->fillEllipse(frame.centreX, frame.centreY, (int32_t) lround(inner * frame.radiusAcross),
                               (int32_t) lround(inner * frame.radiusDown), TFT_BLACK);

    draw_altitude_circle(0, SKY_CIRCLE_COLOUR);
    draw_altitude_circle(SKY_MIDDLE_ALTITUDE, SKY_CIRCLE_COLOUR);

    const int32_t top = frame.centreY - (int32_t) lround(inner * frame.radiusDown) + 1;
    screen.canvas->setTextColor(SKY_CIRCLE_COLOUR, TFT_BLACK);
    screen.canvas->setTextDatum(textdatum_t::top_center);
    screen.canvas->drawString("N", frame.centreX, top);
    screen.canvas->setTextDatum(textdatum_t::top_left);
    screen.canvas->setTextColor(TFT_WHITE, TFT_BLACK);
}

// North up, east left: azimuth runs anticlockwise, as the sky seen from below
static void body_point(const planned_body_t &body, int32_t *x, int32_t *y) {
    const double r = radius_of(rad2deg(body.altitude));
    *x = frame.centreX - (int32_t) lround(r * frame.radiusAcross * sin(body.azimuth));
    *y = frame.centreY - (int32_t) lround(r * frame.radiusDown * cos(body.azimuth));
}

static uint16_t body_colour(const uint8_t body) {
    return planned[body] ? SKY_PLANNED_COLOUR : SKY_BODY_COLOUR;
}

static void draw_body(const planned_body_t &body) {
    int32_t x = 0;
    int32_t y = 0;
    body_point(body, &x, &y);
    const uint16_t colour = body_colour(body.body);

    switch (body.body) {
        case SOLAR_SUN:
            screen.canvas->fillCircle(x, y, SKY_MARK + 1, colour);
            break;
        case SOLAR_MOON:
            screen.canvas->drawCircle(x, y, SKY_MARK + 1, colour);
            break;
        default:
            if (IS_STAR(body.body)) {
                screen.canvas->drawFastHLine(x - SKY_MARK, y, 2 * SKY_MARK + 1, colour);
                screen.canvas->drawFastVLine(x, y - SKY_MARK, 2 * SKY_MARK + 1, colour);
                break;
            }

            screen.canvas->fillRect(x - 1, y - 1, 3, 3, colour);
            break;
    }
}

// As each body is placed: drawn, and shown at once
static void draw_placed(const planned_body_t &body, void *context) {
    draw_body(body);
    screen.canvas->pushSprite(0, 0);
}

// Upright at the right of the circle, read from the top down; a name too long for the height is made smaller
static void draw_name(const char *name, const uint16_t colour) {
    if (!nameReady) {
        return;
    }

    nameSprite.fillSprite(TFT_BLACK);
    nameSprite.setTextColor(colour, TFT_BLACK);
    nameSprite.setTextDatum(textdatum_t::middle_center);
    nameSprite.drawString(name, NAME_WIDTH / 2, NAME_HEIGHT / 2);

    const int32_t height = screen.canvas->height();
    const int32_t left = frame.centreX + (int32_t) lround(frame.radiusAcross) + 1;
    const double room = height - 4;
    const double width = nameSprite.textWidth(name);
    const float zoom = width > room ? (float) (room / width) : 1.0f;

    nameSprite.pushRotateZoom(screen.canvas, (left + screen.canvas->width()) / 2.0f, (height - 1) / 2.0f, 90, zoom,
                              zoom);
}

void SkyPlanisphere::readPlanned() {
    memset(planned, 0, sizeof(planned));

    const bool opened = observationPlan.begin();
    situation = opened ? observationPlan.situation() : plan_situation_t();
    const uint32_t bodies = opened ? observationPlan.count() : 0;
    planned_body_t body;

    for (uint32_t n = 0; n < bodies; n++) {
        const bool read = observationPlan.get(n, &body);
        planned[body.body] = planned[body.body] || read;
    }

    observationPlan.end();
}

void SkyPlanisphere::enter() {
    count = 0;
    marked = 0;
    readPlanned();

    if (!situation.known) {
        screen.message.show(parent, "The plan has no time\nand place, or there\nis no plan");
        return;
    }

    if (!nameReady) {
        nameReady = nameSprite.createSprite(NAME_WIDTH, NAME_HEIGHT) != nullptr && nameSprite.loadFont(NaviMono);
        nameSprite.setPivot(NAME_WIDTH / 2.0f, NAME_HEIGHT / 2.0f);
    }

    if (!nameReady) {
        LOG_ERROR("ER0548", "Planisphere: no room for the name of the marked body");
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

    count = list_bodies_above_horizon(situation, Persistence.getHeightOfEye(), skyBodies, SKY_MAX_BODIES, draw_placed,
                                      nullptr);
    draw();
}

void SkyPlanisphere::draw() {
    screen.clearFullScreen();
    draw_frame();
    screen.printf("%02lu:%02lu\n", (unsigned long) situation.time.hour, (unsigned long) situation.time.minute);

    for (uint32_t n = 0; n < count; n++) {
        draw_body(skyBodies[n]);
    }

    if (count > 0) {
        const planned_body_t &body = skyBodies[marked];
        int32_t x = 0;
        int32_t y = 0;
        body_point(body, &x, &y);
        screen.canvas->drawCircle(x, y, SKY_OUTLINE, SKY_MARK_COLOUR);

        const char *name = starNames.getName(body.body).buffer;
        draw_name(name, body_colour(body.body));
        LOG_STATUS("Planisphere: %s marked, alt %.1f az %.1f%s", name, rad2deg(body.altitude), rad2deg(body.azimuth),
                   planned[body.body] ? ", in the plan" : "");
    }

    screen.canvas->setCursor(0, screen.canvas->height() - screen.canvas->fontHeight());
    screen.printf("%lu", (unsigned long) count);
    screen.updateFullScreen();
}

// The arrow keys, unshifted: ; up and , left back, . down and / right on, around at the ends
bool SkyPlanisphere::notifyCharacter(const char c) {
    const int32_t step = c == ';' || c == ',' ? -1 : c == '.' || c == '/' ? 1 : 0;

    if (step == 0) {
        notifyAnyKey();
        return false;
    }

    if (count == 0) {
        return false;
    }

    marked = (marked + count + step) % count;
    draw();
    return false;
}

// The marked body into the plan, or out of it; what the plan then holds is read back and shown
void SkyPlanisphere::notifyEnter() {
    if (count == 0) {
        return;
    }

    const uint8_t body = skyBodies[marked].body;
    const bool wasPlanned = planned[body];
    const bool opened = observationPlan.begin();
    planned_body_t added;
    const bool changed = opened && (wasPlanned ? observationPlan.remove(body)
                                               : observationPlan.add(body, Persistence.getHeightOfEye(), &added));
    observationPlan.end();

    if (!changed) {
        LOG_ERROR("ER0549", "Planisphere: body %u could not be %s the plan", (unsigned) body,
                  wasPlanned ? "taken out of" : "put in");
    }

    readPlanned();
    draw();
}

void SkyPlanisphere::notifyAnyKey() {
    screen.restoreLayout();
    leave();
}
