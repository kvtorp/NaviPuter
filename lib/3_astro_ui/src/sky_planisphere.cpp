#include "stars_ui.h"
#include <angles.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <navi_font.h>
#include <observation_plan.h>
#include <persistence.h>
#include <math.h>

// Kept off the stack: which bodies are in the plan
static bool planned[256] = {};

// Executing: the plan's entries in its order, a body twice where it is planned twice, and what became of each
typedef enum entry_state_t : uint8_t {
    ENTRY_WAITING,
    ENTRY_TAKEN,
    ENTRY_SKIPPED
} entry_state_t;

static constexpr uint32_t MOST_ENTRIES = 64;
static uint8_t entryBody[MOST_ENTRIES] = {};
static entry_state_t entryState[MOST_ENTRIES] = {};
static uint32_t entryCount = 0;
static uint32_t markedEntry = 0;
static bool skyExecuting = false;

static constexpr uint16_t SKY_LOW_COLOUR = 0x7800;      // Dark red: 0 to 5 degrees, where the sights are poor
static constexpr uint16_t SKY_CIRCLE_COLOUR = TFT_DARKGREY;
static constexpr uint16_t SKY_BODY_COLOUR = TFT_WHITE;
static constexpr uint16_t SKY_MARK_COLOUR = 0x5D7F;     // A light blue, brighter than the plot's
static constexpr uint16_t SKY_WAITING_COLOUR = 0x5D7F;  // Executing: planned, the same blue
static constexpr uint16_t SKY_TAKEN_COLOUR = TFT_GREEN;
static constexpr uint16_t SKY_SKIPPED_COLOUR = TFT_RED;
static constexpr uint16_t SKY_EXECUTING_MARK_COLOUR = TFT_WHITE;
static constexpr uint16_t SKY_ASTERISM_COLOUR = 0x7C76;   // A blue grey, as on the Twilight Sky: the figures guide
static constexpr double SKY_LOW_ALTITUDE = 5;           // Degrees
static constexpr double SKY_MIDDLE_ALTITUDE = 45;
static constexpr int32_t SKY_MARK = 2;                  // Pixels from the centre of a mark to its edge
static constexpr int32_t SKY_OUTLINE = SKY_MARK + 4;    // The radius of the blue outline
static constexpr int32_t SKY_STAR_MARK = 1;             // A star: a small cross, clear of the asterisms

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

// A sunset's or sunrise's sky: the Sun's glow, around its azimuth, radians
static bool glowing = false;
static float glowAzimuth = 0;

/*
 * The zoom: a slice of the sky filling the display. Eight slices of 90 degrees of azimuth, from the zenith to the
 * horizon, centred on north, north-east, east and on around, each overlapping its neighbours by half; and a ninth,
 * the cap within the 45 degree circle. North stays up, as in the whole view: held against the night sky, a display
 * that turned with the zoom or the mark would disorient the navigator. q zooms in to the slice the marked body is
 * most central in, and follows the mark; w zooms out to the whole sky
 */
static constexpr uint8_t SLICE_CAP = 8;
static constexpr int32_t NAME_STRIP = 22;           // Pixels at the right kept for the marked body's name
static constexpr double SLICE_MARGIN = 0.04;        // Of the slice's size, around it
static const char *const SLICE_NAMES[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW", "high" };
static bool zoomed = false;

// The slice of a body: the cap above 45 degrees, else the one whose centre is nearest its azimuth
static uint8_t slice_of(const planned_body_t &body) {
    if (rad2deg(body.altitude) >= 45) {
        return SLICE_CAP;
    }

    return (uint8_t) ((uint32_t) lround(rad2deg(body.azimuth) / 45) % 8);
}

// The whole sky: the horizon the full height, centred
static void frame_whole(const int32_t width, const int32_t height) {
    frame.radiusDown = (height - 1) / 2.0;
    frame.radiusAcross = frame.radiusDown * PIXEL_ASPECT;
    frame.centreX = width / 2;
    frame.centreY = (height - 1) / 2;
}

/*
 * A slice scaled to fill the display left of the name, centred. Its extent in units of the horizon's radius, x to the
 * right and y down as drawn: a slice the centre and its arc of the horizon, the cap a circle of half the radius
 */
static void frame_slice(const uint8_t slice, const int32_t width, const int32_t height) {
    double left = 0;
    double right = 0;
    double top = 0;
    double bottom = 0;

    if (slice == SLICE_CAP) {
        left = top = -0.5;
        right = bottom = 0.5;
    }

    for (int step = -9; step <= 9 && slice != SLICE_CAP; step++) {
        const double azimuth = deg2rad(slice * 45.0 + step * 5.0);
        const double x = -sin(azimuth);
        const double y = -cos(azimuth);
        left = x < left ? x : left;
        right = x > right ? x : right;
        top = y < top ? y : top;
        bottom = y > bottom ? y : bottom;
    }

    const double across = (right - left) * (1 + 2 * SLICE_MARGIN);
    const double down = (bottom - top) * (1 + 2 * SLICE_MARGIN);
    const double room = width - NAME_STRIP;
    const double byHeight = (height - 1) / down;
    const double byWidth = room / (across * PIXEL_ASPECT);

    frame.radiusDown = byHeight < byWidth ? byHeight : byWidth;
    frame.radiusAcross = frame.radiusDown * PIXEL_ASPECT;
    frame.centreX = (int32_t) lround(room / 2 - (left + right) / 2 * frame.radiusAcross);
    frame.centreY = (int32_t) lround((height - 1) / 2.0 - (top + bottom) / 2 * frame.radiusDown);
}

// The radius of an altitude, as a part of the horizon's: the zenith 0, the horizon 1
static double radius_of(const double altitudeDegrees) {
    return (90 - altitudeDegrees) / 90;
}

/*
 * A sunset's or sunrise's sky: the Sun's glow above the 5 degree circle, as on the Twilight Sky. By the distance from
 * the Sun, 50' below the horizon, with the azimuth stretched so that the glow reaches 45 degrees along the horizon on
 * either side of the Sun and 30 degrees up. Pixel by pixel, in floats: a background
 */
static constexpr float GLOW_ALONG = SUN_GLOW_REACH / 45;

static void draw_glow() {
    if (!glowing) {
        return;
    }

    const float low = (float) radius_of(SKY_LOW_ALTITUDE);
    const float high = (float) radius_of(SUN_GLOW_REACH);
    const int32_t width = screen.canvas->width();
    const int32_t height = screen.canvas->height();

    for (int32_t y = 0; y < height; y++) {
        for (int32_t x = 0; x < width; x++) {
            const float across = (float) (x - frame.centreX) / (float) frame.radiusAcross;
            const float down = (float) (y - frame.centreY) / (float) frame.radiusDown;
            const float r = sqrtf(across * across + down * down);

            if (r >= low || r <= high) {
                continue;
            }

            const float azimuth = atan2f(-across, -down);
            const float turn = remainderf(azimuth - glowAzimuth, 2 * (float) M_PI);
            const float along = turn * 180 / (float) M_PI * GLOW_ALONG;
            const float up = 90 * (1 - r) + 50.0f / 60;
            const float fromSun = sqrtf(along * along + up * up);

            if (fromSun < SUN_GLOW_REACH) {
                screen.canvas->drawPixel(x, y, sun_glow_colour(fromSun));
            }
        }
    }
}

static void draw_altitude_circle(const double altitudeDegrees, const uint16_t colour) {
    const double r = radius_of(altitudeDegrees);
    screen.canvas->drawEllipse(frame.centreX, frame.centreY, (int32_t) lround(r * frame.radiusAcross),
                               (int32_t) lround(r * frame.radiusDown), colour);
}

// The rings, and the cardinal points inside them, under the bodies so that none is hidden by them
static void draw_frame() {
    screen.canvas->fillEllipse(frame.centreX, frame.centreY, (int32_t) lround(frame.radiusAcross),
                               (int32_t) lround(frame.radiusDown), SKY_LOW_COLOUR);

    const double inner = radius_of(SKY_LOW_ALTITUDE);
    screen.canvas->fillEllipse(frame.centreX, frame.centreY, (int32_t) lround(inner * frame.radiusAcross),
                               (int32_t) lround(inner * frame.radiusDown), TFT_BLACK);
    draw_glow();

    draw_altitude_circle(0, SKY_CIRCLE_COLOUR);
    draw_altitude_circle(SKY_MIDDLE_ALTITUDE, SKY_CIRCLE_COLOUR);

    // The cardinal points as the sky is seen from below: E on the left, W on the right
    const int32_t down = (int32_t) lround(inner * frame.radiusDown) - 1;
    const int32_t across = (int32_t) lround(inner * frame.radiusAcross) - 1;
    screen.canvas->setTextColor(SKY_CIRCLE_COLOUR, TFT_BLACK);
    screen.canvas->setTextDatum(textdatum_t::top_center);
    screen.canvas->drawString("N", frame.centreX, frame.centreY - down);
    screen.canvas->setTextDatum(textdatum_t::bottom_center);
    screen.canvas->drawString("S", frame.centreX, frame.centreY + down);
    screen.canvas->setTextDatum(textdatum_t::middle_left);
    screen.canvas->drawString("E", frame.centreX - across, frame.centreY);
    screen.canvas->setTextDatum(textdatum_t::middle_right);
    screen.canvas->drawString("W", frame.centreX + across, frame.centreY);
    screen.canvas->setTextDatum(textdatum_t::top_left);
    screen.canvas->setTextColor(TFT_WHITE, TFT_BLACK);
}

// North up, east left: azimuth runs anticlockwise, as the sky seen from below
static void body_point(const planned_body_t &body, int32_t *x, int32_t *y) {
    const double r = radius_of(rad2deg(body.altitude));
    *x = frame.centreX - (int32_t) lround(r * frame.radiusAcross * sin(body.azimuth));
    *y = frame.centreY - (int32_t) lround(r * frame.radiusDown * cos(body.azimuth));
}

// The same in floats, for the background: radians in
static void sky_point(const float altitude, const float azimuth, int32_t *x, int32_t *y) {
    const float r = (float) M_PI_2 - altitude;
    const float scale = r / (float) M_PI_2;
    *x = frame.centreX - (int32_t) lroundf(scale * (float) frame.radiusAcross * sinf(azimuth));
    *y = frame.centreY - (int32_t) lroundf(scale * (float) frame.radiusDown * cosf(azimuth));
}

static void draw_asterism_piece(const float altitude1, const float azimuth1, const float altitude2,
                                const float azimuth2, void *context) {
    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t x2 = 0;
    int32_t y2 = 0;
    sky_point(altitude1, azimuth1, &x1, &y1);
    sky_point(altitude2, azimuth2, &x2, &y2);
    screen.canvas->drawLine(x1, y1, x2, y2, SKY_ASTERISM_COLOUR);
}

// The asterisms under the bodies: what the eye finds in the sky, to find the bodies by
static void draw_asterisms(const plan_situation_t &situation) {
    trace_asterisms(situation, draw_asterism_piece, nullptr);
}

uint16_t planned_colour() {
    return screen.isNight() ? Screen::nightOrange(255) : TFT_GREEN;
}

// Executing, by its entries: blue while one waits, green once taken, red if every one was skipped. At night blue and
// green turn the same red, so a waiting body takes the planned orange: what is left to shoot stands out, the taken ones
// a quieter red, the skipped dimmer still
static uint16_t executing_colour(const uint8_t body) {
    bool waiting = false;
    bool taken = false;
    bool skipped = false;

    for (uint32_t n = 0; n < entryCount; n++) {
        waiting = waiting || (entryBody[n] == body && entryState[n] == ENTRY_WAITING);
        taken = taken || (entryBody[n] == body && entryState[n] == ENTRY_TAKEN);
        skipped = skipped || (entryBody[n] == body && entryState[n] == ENTRY_SKIPPED);
    }

    const uint16_t waitingColour = screen.isNight() ? planned_colour() : SKY_WAITING_COLOUR;
    return waiting ? waitingColour : taken ? SKY_TAKEN_COLOUR : skipped ? SKY_SKIPPED_COLOUR : SKY_BODY_COLOUR;
}

static uint16_t body_colour(const uint8_t body) {
    if (skyExecuting) {
        return executing_colour(body);
    }

    return planned[body] ? planned_colour() : SKY_BODY_COLOUR;
}

static void draw_body(const planned_body_t &body) {
    int32_t x = 0;
    int32_t y = 0;
    body_point(body, &x, &y);
    const uint16_t colour = body_colour(body.body);

    // A star in the plan stands out by its size as well as its colour
    const int32_t arm = planned[body.body] ? SKY_MARK : SKY_STAR_MARK;

    switch (body.body) {
        case SOLAR_SUN:
            screen.canvas->fillCircle(x, y, SKY_MARK + 1, colour);
            break;
        case SOLAR_MOON:
            screen.canvas->drawCircle(x, y, SKY_MARK + 1, colour);
            break;
        default:
            if (IS_STAR(body.body)) {
                screen.canvas->drawFastHLine(x - arm, y, 2 * arm + 1, colour);
                screen.canvas->drawFastVLine(x, y - arm, 2 * arm + 1, colour);
                break;
            }

            screen.canvas->fillRect(x - 1, y - 1, 3, 3, colour);
            break;
    }
}

// As each body is placed: drawn, and shown at once, in the palette
static void draw_placed(const planned_body_t &body, void *context) {
    draw_body(body);
    screen.showFullScreen();
}

/*
 * Upright at the right of the circle, read from the top down, centred; a name too long for the height starts at the
 * top and runs off the bottom. Never scaled: the font is thin and drawn to the pixel, and scaled it blurs
 */
static void draw_name(const char *name, const uint16_t colour) {
    if (!nameReady) {
        return;
    }

    const int32_t height = screen.canvas->height();
    const int32_t room = height - 4;
    const bool tooLong = nameSprite.textWidth(name) > room;

    nameSprite.fillSprite(TFT_BLACK);
    nameSprite.setTextColor(colour, TFT_BLACK);
    nameSprite.setTextDatum(tooLong ? textdatum_t::middle_left : textdatum_t::middle_center);
    nameSprite.drawString(name, tooLong ? (NAME_WIDTH - room) / 2 : NAME_WIDTH / 2, NAME_HEIGHT / 2);

    // Right of the circle; zoomed, in the strip kept at the right
    const int32_t left = zoomed ? screen.canvas->width() - NAME_STRIP
                                : frame.centreX + (int32_t) lround(frame.radiusAcross) + 1;
    nameSprite.pushRotateZoom(screen.canvas, (left + screen.canvas->width()) / 2.0f, (height - 1) / 2.0f, 90, 1.0f,
                              1.0f);
}

// The place of a body in the list above the horizon; count if it is not there
static uint32_t sky_index_of(const planned_body_t *bodies, const uint8_t body, const uint32_t count) {
    uint32_t n = 0;

    while (n < count && bodies[n].body != body) {
        n++;
    }

    return n;
}

void SkyPlanisphere::readPlanned() {
    memset(planned, 0, sizeof(planned));
    entryCount = 0;

    const bool opened = observationPlan.begin();
    const plan_situation_t planSituation = opened ? observationPlan.situation() : plan_situation_t();
    const bool shown = !given || !planSituation.known;
    const uint32_t bodies = opened && shown ? observationPlan.count() : 0;
    planned_body_t body;

    for (uint32_t n = 0; n < bodies; n++) {
        const bool read = observationPlan.get(n, &body);
        planned[body.body] = planned[body.body] || read;

        if (read && entryCount < MOST_ENTRIES) {
            entryBody[entryCount] = body.body;
            entryState[entryCount] = ENTRY_WAITING;
            entryCount++;
        }
    }

    observationPlan.end();
    situation = given ? situation : planSituation;

    if (bodies > MOST_ENTRIES) {
        LOG_ERROR("ER0551", "Planisphere: the plan has %lu bodies, the first %lu executed", (unsigned long) bodies,
                  (unsigned long) MOST_ENTRIES);
    }
}

// The planned bodies below the horizon skipped; the mark on the first waiting, or done
void SkyPlanisphere::startExecuting() {
    for (uint32_t n = 0; n < entryCount; n++) {
        if (sky_index_of(skyBodies.get(), entryBody[n], count) == count) {
            entryState[n] = ENTRY_SKIPPED;
            LOG_STATUS("Planisphere: %s below the horizon, skipped", starNames.getName(entryBody[n]).buffer);
        }
    }

    markedEntry = entryCount > 0 ? entryCount - 1 : 0;

    if (entryCount == 0 || !markNextPlanned(1, true)) {
        finished = true;
        LOG_STATUS("Planisphere: no planned body to observe");
        leaveView();
        return;
    }

    draw();
}

// From the marked entry on, step by step around: the first above the horizon, and waiting if asked
bool SkyPlanisphere::markNextPlanned(const int32_t step, const bool waiting) {
    for (uint32_t i = 1; i <= entryCount; i++) {
        const uint32_t e = (uint32_t) (((int32_t) markedEntry + step * (int32_t) i) % (int32_t) entryCount +
                                       (int32_t) entryCount) % entryCount;
        const bool inSky = sky_index_of(skyBodies.get(), entryBody[e], count) < count;

        if (inSky && (!waiting || entryState[e] == ENTRY_WAITING)) {
            markedEntry = e;
            return true;
        }
    }

    return false;
}

void SkyPlanisphere::handled(const bool taken) {
    entryState[markedEntry] = taken ? ENTRY_TAKEN : ENTRY_SKIPPED;
    LOG_STATUS("Planisphere: %s %s", starNames.getName(entryBody[markedEntry]).buffer, taken ? "observed" : "skipped");

    if (!markNextPlanned(1, true)) {
        finished = true;
        LOG_STATUS("Planisphere: every planned body observed or skipped");
        leaveView();
        return;
    }

    draw();
}

void SkyPlanisphere::resume() {
    // Back from the question whether to replace a plan for a time and place: 0 replaces it, the body its first
    if (replaceAsked) {
        replaceAsked = false;
        const bool replace = replaceInput.set && replaceInput.goAhead;

        if (replace && !makeBodiesOnlyPlan()) {
            screen.message.show(this, "Plan could not\nbe made");
            return;
        }

        if (replace) {
            togglePlanned(replaceBody);
            return;
        }

        draw();
        return;
    }

    if (sight.outcome == Sight::TAKEN) {
        handled(true);
        return;
    }

    if (sight.outcome == Sight::SKIPPED) {
        handled(false);
        return;
    }

    draw();
}

// ************** A sight of one planned body

void SkyPlanisphere::Sight::enter() {
    outcome = NOTHING;
    strncpy(stepText, step, sizeof(stepText) - 1);
    limbInput.skippable = true;
    timeInput.skippable = true;
    altitudeInput.skippable = true;
    bodyTaken(body.body);
}

void SkyPlanisphere::Sight::sightSaved() {
    outcome = TAKEN;
    leave();
}

void SkyPlanisphere::Sight::bodySkipped() {
    outcome = SKIPPED;
    leave();
}

// A plan for now, at the origin; false, said on a message, if there is no origin or the plan could not be made
bool SkyPlanisphere::makePlan() {
    plan_situation_t hereAndNow;

    if (!situation_here_and_now(&hereAndNow)) {
        screen.message.show(parent, "No plan, and no\norigin to make\none for");
        return false;
    }

    const bool made = observationPlan.create(hereAndNow);
    observationPlan.end();

    if (!made) {
        LOG_ERROR("ER0550", "Planisphere: a plan for now at the origin could not be made");
        screen.message.show(parent, "Plan could not\nbe made");
        return false;
    }

    LOG_STATUS("Planisphere: no plan, one made for now at the origin");
    return true;
}

void SkyPlanisphere::openGiven(Page *returnTo, const plan_situation_t &sky, const char *heading) {
    situation = sky;
    strncpy(givenHeading, heading, sizeof(givenHeading) - 1);
    open(returnTo);
}

bool SkyPlanisphere::takeSituation() {
    glowing = false;

    // A sunset's or sunrise's sky glows around the Sun, if it can be placed
    if (given) {
        planned_body_t sun;
        glowing = place_planned_body(situation, SOLAR_SUN, Persistence.getHeightOfEye(), &sun);
        glowAzimuth = (float) sun.azimuth;
        readPlanned();
        return true;
    }

    // Opening the plan deletes one that cannot be read: then there is none, and one is made; never when executing,
    // which is given a plan
    const bool readable = observationPlan.begin();
    observationPlan.end();

    if (!executing && !readable && !observationPlan.exists() && !makePlan()) {
        return false;
    }

    readPlanned();

    if (!situation.known) {
        screen.message.show(parent, "The plan has no\ntime and place");
        return false;
    }

    return true;
}

void SkyPlanisphere::printHeading(const bool sliced, const uint8_t slice) {
    const char *zoom = sliced ? SLICE_NAMES[slice] : "";
    const char *gap = sliced ? " " : "";

    if (given) {
        screen.printf("%s%s%s\n", givenHeading, gap, zoom);
        return;
    }

    screen.printf("%02lu:%02lu%s%s\n", (unsigned long) situation.time.hour, (unsigned long) situation.time.minute, gap,
                  zoom);
}

void SkyPlanisphere::enter() {
    count = 0;
    marked = 0;
    finished = false;
    choice = 0;
    skyExecuting = executing;

    if (!takeSituation()) {
        return;
    }

    if (!nameReady) {
        nameReady = nameSprite.createSprite(NAME_WIDTH, NAME_HEIGHT) != nullptr && nameSprite.loadFont(NaviMono);
        nameSprite.setPivot(NAME_WIDTH / 2.0f, NAME_HEIGHT / 2.0f);
    }

    if (!nameReady) {
        LOG_ERROR("ER0548", "Planisphere: no room for the name of the marked body");
    }

    if (!hold_page_memory(skyBodies, SKY_MAX_BODIES, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    screen.clearFullScreen();
    zoomed = false;
    frame_whole(screen.canvas->width(), screen.canvas->height());

    draw_frame();
    draw_asterisms(situation);
    printHeading(false, 0);
    screen.updateFullScreen();

    count = list_bodies_above_horizon(situation, Persistence.getHeightOfEye(), skyBodies.get(), SKY_MAX_BODIES,
                                      draw_placed, nullptr);

    if (executing) {
        startExecuting();
        return;
    }

    draw();
}

void SkyPlanisphere::draw() {
    // Executing, the marked entry's body; it is above the horizon, or it would not be marked
    const uint32_t shown = executing ? sky_index_of(skyBodies.get(), entryBody[markedEntry], count) : marked;
    const bool sliced = zoomed && shown < count;
    const uint8_t slice = sliced ? slice_of(skyBodies[shown]) : 0;

    // Zoomed, the slice of the marked body, so that the mark is always in view
    if (sliced) {
        frame_slice(slice, screen.canvas->width(), screen.canvas->height());
    } else {
        frame_whole(screen.canvas->width(), screen.canvas->height());
    }

    screen.clearFullScreen();
    draw_frame();
    draw_asterisms(situation);
    printHeading(sliced, slice);

    for (uint32_t n = 0; n < count; n++) {
        draw_body(skyBodies[n]);
    }

    if (shown < count) {
        const planned_body_t &body = skyBodies[shown];
        int32_t x = 0;
        int32_t y = 0;
        body_point(body, &x, &y);
        screen.canvas->drawCircle(x, y, SKY_OUTLINE, executing ? SKY_EXECUTING_MARK_COLOUR : SKY_MARK_COLOUR);

        const char *name = starNames.getName(body.body).buffer;
        draw_name(name, body_colour(body.body));
        LOG_STATUS("Planisphere: %s marked, alt %.1f az %.1f%s", name, rad2deg(body.altitude), rad2deg(body.azimuth),
                   planned[body.body] ? ", in the plan" : "");
    }

    screen.canvas->setCursor(0, screen.canvas->height() - screen.canvas->fontHeight());
    screen.printf("%lu", (unsigned long) count);
    screen.updateFullScreen();
}

/*
 * The body nearest the mark in an arrow's direction on the screen, as the Twilight Sky walks its figures: the distance
 * along the direction, and twice that aside from it; only those planned while executing. count where there is none:
 * the mark stays, at the edge
 */
static uint32_t body_towards(const planned_body_t *bodies, const uint32_t count, const uint32_t from,
                             const int32_t across, const int32_t down, const bool plannedOnly) {
    int32_t fromX = 0;
    int32_t fromY = 0;
    body_point(bodies[from], &fromX, &fromY);
    uint32_t best = count;
    int32_t bestScore = INT32_MAX;

    for (uint32_t n = 0; n < count; n++) {
        int32_t x = 0;
        int32_t y = 0;
        body_point(bodies[n], &x, &y);
        const int32_t dx = x - fromX;
        const int32_t dy = y - fromY;
        const int32_t along = dx * across + dy * down;
        const int32_t aside = abs(dx * down) + abs(dy * across);
        const int32_t score = along + 2 * aside;
        const bool candidate = n != from && along > 0 && (!plannedOnly || planned[bodies[n].body]);

        if (candidate && score < bestScore) {
            best = n;
            bestScore = score;
        }
    }

    return best;
}

/*
 * The arrow keys, unshifted, move the mark across the screen: ; up, . down, , left, / right, to the nearest body that
 * way, and no further at the edge. Executing, among the planned bodies only, and - and = step through them in the
 * plan's order, as the plan's pages. q zooms in to the marked body's slice, w out to the whole sky. A sunset's or
 * sunrise's sky takes a digit for the next. Other keys do nothing
 */
bool SkyPlanisphere::notifyCharacter(const char c) {
    const int32_t across = c == ',' ? -1 : c == '/' ? 1 : 0;
    const int32_t down = c == ';' ? -1 : c == '.' ? 1 : 0;

    if (c == 'q' || c == 'Q' || c == 'w' || c == 'W') {
        zoomed = c == 'q' || c == 'Q';
        LOG_STATUS("Planisphere: %s", zoomed ? "a slice" : "the whole sky");
        draw();
        return false;
    }

    // Executing, X skips the marked body
    if (executing && (c == 'x' || c == 'X')) {
        handled(false);
        return false;
    }

    // A sunset's or sunrise's sky: a digit leaves for that latitude's; other keys nothing
    if (given && c >= '1' && c <= '9') {
        choice = (uint8_t) (c - '0');
        leaveView();
        return false;
    }

    if (executing && page_step(c) != 0) {
        markInPlanOrder(page_step(c));
        return false;
    }

    const uint32_t from = executing ? sky_index_of(skyBodies.get(), entryBody[markedEntry], count) : marked;

    if ((across == 0 && down == 0) || from >= count) {
        return false;
    }

    const uint32_t next = body_towards(skyBodies.get(), count, from, across, down, executing);

    if (next == count) {
        return false;
    }

    if (executing) {
        markEntryOf(skyBodies[next].body);
    } else {
        marked = next;
    }

    draw();
    return false;
}

// The next planned body above the horizon in the plan's order, back or on, stopping at the plan's ends
void SkyPlanisphere::markInPlanOrder(const int32_t step) {
    for (int32_t e = (int32_t) markedEntry + step; e >= 0 && e < (int32_t) entryCount; e += step) {
        if (sky_index_of(skyBodies.get(), entryBody[e], count) < count) {
            markedEntry = (uint32_t) e;
            draw();
            return;
        }
    }
}

// The plan's entry for a body, the first if it is planned twice
void SkyPlanisphere::markEntryOf(const uint8_t body) {
    for (uint32_t e = 0; e < entryCount; e++) {
        if (entryBody[e] == body) {
            markedEntry = e;
            return;
        }
    }
}

// Executing, a sight of the marked body; else the marked body into the plan, or out of it, and what the plan then
// holds is read back and shown
void SkyPlanisphere::notifyEnter() {
    if (given && count > 0) {
        toggleBodiesOnly(skyBodies[marked].body);
        return;
    }

    if (given) {
        return;
    }

    if (executing) {
        const planned_body_t &body = skyBodies[sky_index_of(skyBodies.get(), entryBody[markedEntry], count)];
        sight.body = body;
        snprintf(sight.step, sizeof(sight.step), "%lu/%lu Alt %.0f Az %.0f\n", (unsigned long) markedEntry + 1,
                 (unsigned long) entryCount, rad2deg(body.altitude), whole_azimuth(body.azimuth));
        screen.restoreLayout();
        sight.open(this);
        return;
    }

    if (count == 0) {
        return;
    }

    togglePlanned(skyBodies[marked].body);
}

// In or out by the plan as it is now, which a new plan may just have replaced
void SkyPlanisphere::togglePlanned(const uint8_t body) {
    readPlanned();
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

bool SkyPlanisphere::makeBodiesOnlyPlan() {
    const bool made = observationPlan.create(plan_situation_t());
    observationPlan.end();

    if (!made) {
        LOG_ERROR("ER0557", "Planisphere: a bodies-only plan could not be made");
        return false;
    }

    LOG_STATUS("Planisphere: a bodies-only plan made");
    return true;
}

/*
 * The plan as it is: bodies only, the body toggled; for a time and place with bodies, the question first; none,
 * unreadable (opening deletes it) or for a time and place but empty, a bodies-only one made, the body its first
 */
void SkyPlanisphere::toggleBodiesOnly(const uint8_t body) {
    const bool opened = observationPlan.begin();
    const plan_situation_t current = opened ? observationPlan.situation() : plan_situation_t();
    const uint32_t bodies = opened ? observationPlan.count() : 0;
    observationPlan.end();

    if (current.known && bodies > 0) {
        snprintf(replaceText, sizeof(replaceText),
                 "The plan is for\n%04lu-%02lu-%02lu %02lu:%02lu\nwith %lu %s\n\nReplace it with a\nbodies-only plan?",
                 (unsigned long) current.time.year, (unsigned long) current.time.month,
                 (unsigned long) current.time.day, (unsigned long) current.time.hour,
                 (unsigned long) current.time.minute, (unsigned long) bodies, bodies == 1 ? "body" : "bodies");
        replaceInput.question = replaceText;
        replaceInput.keepLabel = "Keep";
        replaceInput.goLabel = "Replace";
        replaceAsked = true;
        replaceBody = body;
        screen.restoreLayout();
        replaceInput.open(this);
        return;
    }

    if ((!opened || current.known) && !makeBodiesOnlyPlan()) {
        screen.message.show(this, "Plan could not\nbe made");
        return;
    }

    togglePlanned(body);
}

void SkyPlanisphere::released() {
    skyBodies.reset();
}

void SkyPlanisphere::leaveView() {
    screen.restoreLayout();
    leave();
}
