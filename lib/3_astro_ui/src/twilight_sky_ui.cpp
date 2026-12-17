#include "stars_ui.h"
#include <angles.h>
#include <device_clock.h>
#include <logging.h>
#include <observation_plan.h>
#include <places.h>
#include <stars_calc.h>
#include <string.h>

// The chart of the date: some 5 KB, from the heap while the page is open (TwilightSky::released)
static std::unique_ptr<twilight_sky_t> sky;

/*
 * The sausage, under a line for the date: the sky cut in orange peels, the great circles through the Sun and the
 * antisun, each the vertical through the Sun of an observer at sunset (twilight_sky.h). The block in the middle:
 * across, the sunset zeniths, from where the sunsets stop in the south on the left to where they stop in the north on
 * the right; down each column, that observer's vertical through the Sun, the point opposite the sunset at the top, the
 * zenith on the middle line, the sunset at the bottom. The caps: the planispheres of the observers at the ends, beyond
 * their verticals through the Sun, the antisun's side up: each the half of its sky the block does not hold. Together
 * the whole sky, each star in one place. All 5 degrees above the horizon and up, at one scale throughout.
 *
 * At sunrise the same, mirrored: the morning's zeniths across, the Sun at the top. So east is up and north to the
 * right in both, and neither shows the sky mirrored. The Sun's side glows, at the bottom at sunset, at the top at
 * sunrise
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
static constexpr int32_t PLANNED_MARK = 2;          // A star in the plan stands out by its size as well

static constexpr int8_t LATITUDE_TICKS[] = { -60, -30, 0, 30, 60 };


// The chart drawn: the morning's, at sunrise, or the evening's, at sunset
static bool rising = false;

// The bodies of a bodies-only plan, made on the sunsets' and sunrises' planispheres; none for a plan for a time and
// place, which is not of this chart. Read as the chart is opened and on the way back from a planisphere
static bool planned[256] = {};

static void read_planned() {
    memset(planned, 0, sizeof(planned));
    const bool opened = observationPlan.begin();
    const bool bodiesOnly = opened && !observationPlan.situation().known;
    const uint32_t bodies = bodiesOnly ? observationPlan.count() : 0;
    planned_body_t body;

    for (uint32_t n = 0; n < bodies; n++) {
        const bool read = observationPlan.get(n, &body);
        planned[body.body] = planned[body.body] || read;
    }

    observationPlan.end();
}

// The sunset of the device's date: the more useful of the two, watched as it comes, the stars after
void TwilightSky::enter() {
    if (!hold_page_memory(sky, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    const timepoint_t now = get_now();
    julianDay = julian_day_number(now.year, now.month, now.day);
    sunrise = false;
    read_planned();
    compute();
    draw();
}

// The line above the chart: the date and the event
static void print_date(const uint32_t julianDay, const bool sunrise) {
    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t day = 0;
    calendar_date_of(julianDay, &year, &month, &day);
    screen.printf("%04lu-%02lu-%02lu %s", (unsigned long) year, (unsigned long) month, (unsigned long) day,
                  sunrise ? "sunrise" : "sunset");
}

static void draw_glow();
static void draw_outline();
static void draw_asterism_line(uint16_t asterism, const float from[3], const float to[3], void *context);
static void draw_body(const sky_body_place_t &place);

/*
 * The chart drawn as it is computed, as the planisphere is: once the Sun has set the frame, the glow, the outline and
 * the asterisms, none chosen; then each star and planet as it is placed. Shown each time, in the palette
 */
static void draw_placed(const twilight_sky_t &placedSky, const sky_body_place_t *placed, void *context) {
    static const int32_t none = -1;

    if (placed == nullptr) {
        draw_glow();
        draw_outline();
        trace_asterism_lines(draw_asterism_line, (void *) &none);
        screen.showFullScreen();
        return;
    }

    draw_body(*placed);
    screen.showFullScreen();
}

void TwilightSky::compute() {
    rising = sunrise;
    screen.clearFullScreen();
    print_date(julianDay, sunrise);
    screen.showFullScreen();

    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t day = 0;
    calendar_date_of(julianDay, &year, &month, &day);
    computed = compute_twilight_sky(year, month, day, sky.get(), draw_placed, nullptr);
}

/*
 * The arrows walk the asterisms on the chart: ; up, . down, , left, / right. - and = the sunrise or sunset before and
 * after, in turn: a date's sunrise, its sunset, the next date's sunrise. 1 to 9 that sunset's or sunrise's
 * planisphere: 1 the southern end, 9 the northern, between them 60, 40 and 20 south, the equator, 20, 40 and 60 north
 */
bool TwilightSky::notifyCharacter(const char c) {
    const int32_t across = c == ',' ? -1 : c == '/' ? 1 : 0;
    const int32_t down = c == ';' ? -1 : c == '.' ? 1 : 0;

    if (across != 0 || down != 0) {
        select(across, down);
        return false;
    }

    if (c >= '1' && c <= '9') {
        openPlanisphere((uint8_t) (c - '0'));
        return false;
    }

    if (c != '-' && c != '=') {
        return false;
    }

    // On from a sunset to the next date's sunrise, back from a sunrise to the date before's sunset; the date's
    // computed again only then
    const bool on = c == '=';
    const bool newDate = on == !sunrise;
    julianDay += newDate ? (on ? 1 : -1) : 0;
    sunrise = !sunrise;

    if (newDate) {
        compute();
    }

    draw();
    return false;
}

// Esc lets go of the asterism first, then leaves
void TwilightSky::notifyEsc() {
    if (selected >= 0) {
        selected = -1;
        draw();
        return;
    }

    screen.restoreLayout();
    leave();
}

// The three parts of the chart: each direction is in one
typedef enum { BLOCK, SOUTH_CAP, NORTH_CAP } chart_part_t;

/*
 * A cap: centred on its end of the zeniths, east up, out from the block; false beyond the reach. East is the antisun
 * at sunset and the Sun at sunrise; out, away from the block, is east of the antisun at sunset at both ends, west of
 * it at sunrise. So north is to the right and the sky is never seen mirrored
 */
static bool cap_point(const Vector3D &direction, const chart_part_t cap, int32_t *x, int32_t *y) {
    const Vector3D zenith = peel_end(*sky, cap == NORTH_CAP);
    const double cosine = dot(direction, zenith);
    const double fromZenith = rad2deg(acos(cosine > 1 ? 1 : cosine < -1 ? -1 : cosine));

    if (fromZenith > REACH) {
        return false;
    }

    const Vector3D east = rising ? sky->sun : sky->antisun;
    const Vector3D out = rising ? sky->east * -1.0 : sky->east;
    const Vector3D up = unit(east - dot(east, zenith) * zenith);
    const Vector3D across = direction - dot(direction, zenith) * zenith;
    const double length = norm(across);
    const double upwards = length > 0 ? dot(across, up) / length : 0;
    const double outwards = length > 0 ? dot(across, out) / length : 0;
    const int32_t centre = cap == NORTH_CAP ? BLOCK_RIGHT : BLOCK_LEFT;
    const int32_t sideways = (int32_t) lround(fromZenith * outwards * SCALE);

    *x = cap == NORTH_CAP ? centre + sideways : centre - sideways;
    *y = MIDDLE_Y - (int32_t) lround(fromZenith * upwards * SCALE);
    return true;
}

/*
 * Where a direction is on the chart: the block if its peel holds a sunset zenith, or at sunrise a sunrise zenith, else
 * the cap that reaches it. In the block north to the right, and east up: the antisun's side at sunset, the Sun's at
 * sunrise
 */
static bool chart_point(const Vector3D &direction, chart_part_t *part, int32_t *x, int32_t *y) {
    double along = 0;
    double above = 0;
    peel_coordinates(*sky, direction, &along, &above);

    if (rising ? along <= 0 : along >= 0) {
        *part = BLOCK;
        *x = BLOCK_RIGHT - (int32_t) lround(fabs(rad2deg(along)) * SCALE);
        *y = MIDDLE_Y + (int32_t) lround((rising ? 1 : -1) * rad2deg(above) * SCALE);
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

        if (!horizon_zenith(*sky, deg2rad(latitude), rising, &zenith)) {
            continue;
        }

        peel_coordinates(*sky, zenith, &along, &above);
        const int32_t x = BLOCK_RIGHT - (int32_t) lround(fabs(rad2deg(along)) * SCALE);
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

/*
 * Where each asterism is on the chart: the middle of the ends of its lines drawn, to walk them by; none drawn, not on
 * the chart. Measured before drawing, the chosen one drawn last, as bright as the stars
 */
static constexpr uint16_t MOST_ASTERISMS = 64;
static int32_t asterismX[MOST_ASTERISMS] = {};
static int32_t asterismY[MOST_ASTERISMS] = {};
static int32_t asterismEnds[MOST_ASTERISMS] = {};

static void measure_asterism_line(const uint16_t asterism, const float from[3], const float to[3], void *context) {
    chart_part_t part1 = BLOCK;
    chart_part_t part2 = BLOCK;
    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t x2 = 0;
    int32_t y2 = 0;
    const bool both = chart_point({ from[0], from[1], from[2] }, &part1, &x1, &y1) &&
                      chart_point({ to[0], to[1], to[2] }, &part2, &x2, &y2);
    const bool drawn = both && (part1 == part2 || (abs(x2 - x1) <= LONGEST_JUMP && abs(y2 - y1) <= LONGEST_JUMP));

    if (!drawn || asterism >= MOST_ASTERISMS) {
        return;
    }

    asterismX[asterism] += x1 + x2;
    asterismY[asterism] += y1 + y2;
    asterismEnds[asterism] += 2;
}

static void measure_asterisms() {
    memset(asterismX, 0, sizeof(asterismX));
    memset(asterismY, 0, sizeof(asterismY));
    memset(asterismEnds, 0, sizeof(asterismEnds));
    trace_asterism_lines(measure_asterism_line, nullptr);
}

static bool on_chart(const int32_t asterism) {
    return asterism >= 0 && asterism < MOST_ASTERISMS && asterismEnds[asterism] > 0;
}

// The context: the chosen asterism. The others dim, and on a second pass the chosen one bright
static void draw_asterism_line(const uint16_t asterism, const float from[3], const float to[3], void *context) {
    const int32_t chosen = *(const int32_t *) context;

    if ((int32_t) asterism == chosen) {
        return;
    }

    draw_between({ from[0], from[1], from[2] }, { to[0], to[1], to[2] }, ASTERISM_COLOUR);
}

static void draw_chosen_line(const uint16_t asterism, const float from[3], const float to[3], void *context) {
    if ((int32_t) asterism == *(const int32_t *) context) {
        draw_between({ from[0], from[1], from[2] }, { to[0], to[1], to[2] }, BODY_COLOUR);
    }
}

/*
 * The nearest asterism on the chart the arrow's way, from the chosen one, or with none chosen from the edge the arrow
 * leads away from; the distance across the arrow's way counted twice. -1 if there is none that way
 */
static int32_t asterism_towards(const int32_t from, const int32_t across, const int32_t down) {
    const bool chosen = on_chart(from);
    const int32_t fromX = chosen ? asterismX[from] / asterismEnds[from] : across > 0 ? 0 : across < 0 ? 240 : 120;
    const int32_t fromY = chosen ? asterismY[from] / asterismEnds[from] : down > 0 ? 0 : down < 0 ? 135 : MIDDLE_Y;
    int32_t best = -1;
    int32_t bestScore = INT32_MAX;

    for (int32_t n = 0; n < asterism_count() && n < MOST_ASTERISMS; n++) {
        const int32_t dx = on_chart(n) ? asterismX[n] / asterismEnds[n] - fromX : 0;
        const int32_t dy = on_chart(n) ? asterismY[n] / asterismEnds[n] - fromY : 0;
        const int32_t along = dx * across + dy * down;
        const int32_t aside = abs(dx * down) + abs(dy * across);
        const int32_t score = along + 2 * aside;

        if (on_chart(n) && n != from && along > 0 && score < bestScore) {
            best = n;
            bestScore = score;
        }
    }

    return best;
}

void TwilightSky::select(const int32_t across, const int32_t down) {
    const int32_t next = asterism_towards(selected, across, down);

    if (next < 0) {
        return;
    }

    selected = next;
    LOG_STATUS("Twilight sky: %s", asterism_name((uint16_t) selected));
    draw();
}

// Kept off the stack, as the pages are: a sunset's or a sunrise's sky at a latitude, from a digit
static SkyPlanisphere horizonPlanisphere(false, true);

static constexpr double PLANISPHERE_LATITUDES[] = { 0, -60, -40, -20, 0, 20, 40, 60, 0 };    // 1 and 9: the ends

void TwilightSky::openPlanisphere(const uint8_t digit) {
    Vector3D zenith = {};
    const bool end = digit == 1 || digit == 9;
    const bool found = computed && (end || horizon_zenith(*sky, deg2rad(PLANISPHERE_LATITUDES[digit - 1]), sunrise,
                                                          &zenith));

    if (!found) {
        return;
    }

    zenith = end ? peel_end(*sky, digit == 9) : zenith;
    plan_situation_t situation;
    horizon_situation(*sky, zenith, sunrise, &situation);
    situation.place = PLAN_PLACE_ORIGIN;
    strncpy(situation.placeName.buffer, ORIGIN_WAYPOINT, FILE_STRING_LENGTH);

    // Sunset or Sunrise over the latitude in whole degrees, N or S; the equator bare
    const long degrees = lround(fabs(situation.position.latitude));
    const char *side = degrees == 0 ? "" : situation.position.latitude > 0 ? "N" : "S";
    char heading[24] = {};
    snprintf(heading, sizeof(heading), "%s\n%ld%s", sunrise ? "Sunrise" : "Sunset", degrees, side);
    LOG_STATUS("Twilight sky: the %s at %ld%s, %02lu:%02lu UTC at longitude 0", sunrise ? "sunrise" : "sunset", degrees,
               side, (unsigned long) situation.time.hour, (unsigned long) situation.time.minute);
    horizonPlanisphere.openGiven(this, situation, heading);
}

void TwilightSky::released() {
    sky.reset();
}

// Back from a sunset's or a sunrise's sky: on to the next if a digit was pressed there, else the chart as it was
void TwilightSky::resume() {
    read_planned();
    const uint8_t digit = horizonPlanisphere.chosen();

    if (digit != 0) {
        openPlanisphere(digit);
        return;
    }

    draw();
}

// The Moon's day: a line through its hours, a ring at 0h UTC, a dot every 6 hours after
static void draw_moon_path() {
    for (uint8_t hour = 0; hour <= TWILIGHT_MOON_HOURS; hour++) {
        if (hour > 0) {
            draw_between(sky->moon[hour - 1], sky->moon[hour], MOON_COLOUR);
        }

        chart_part_t part = BLOCK;
        int32_t x = 0;
        int32_t y = 0;

        if (!chart_point(sky->moon[hour], &part, &x, &y)) {
            continue;
        }

        if (hour == 0) {
            screen.canvas->drawCircle(x, y, 3, MOON_COLOUR);
        } else if (hour % 6 == 0) {
            screen.canvas->fillCircle(x, y, 1, MOON_COLOUR);
        }
    }
}

// A star as a cross, a planet as a filled square, as on the planisphere, a planned one green, a star larger; nothing if
// off the chart
static void draw_body(const sky_body_place_t &place) {
    chart_part_t part = BLOCK;
    int32_t x = 0;
    int32_t y = 0;

    if (!chart_point(place.direction, &part, &x, &y)) {
        return;
    }

    const uint16_t colour = planned[place.body] ? planned_colour() : BODY_COLOUR;
    const int32_t arm = planned[place.body] ? PLANNED_MARK : MARK;

    if (IS_STAR(place.body)) {
        screen.canvas->drawFastHLine(x - arm, y, 2 * arm + 1, colour);
        screen.canvas->drawFastVLine(x, y - arm, 2 * arm + 1, colour);
        return;
    }

    screen.canvas->fillRect(x - 1, y - 1, 3, 3, colour);
}

static void draw_bodies() {
    for (uint32_t n = 0; n < sky->bodyCount; n++) {
        draw_body(sky->bodies[n]);
    }
}

/*
 * The Sun's side, glowing: by the distance from the Sun, yellow at the edge, through orange to black 30 degrees out.
 * In the block the distance is the depression and the zeniths' 90 degrees, plus the height towards the Sun; in a cap,
 * from its zenith 90 degrees and the depression from the Sun, by the cosines. Under everything else, the half of the
 * chart towards the Sun only, in floats: a background
 */
static constexpr float GLOW_EDGE = 5 + 50.0f / 60;  // Degrees from the Sun at 5 above the horizon: the brightest

uint16_t sun_glow_colour(const float fromSun) {
    const float strength = (SUN_GLOW_REACH - fromSun) / (SUN_GLOW_REACH - GLOW_EDGE);
    const float t = strength > 1 ? 1 : strength < 0 ? 0 : strength;
    const uint8_t red = (uint8_t) (150 * t);
    const uint8_t green = (uint8_t) (85 * t * t);
    const uint8_t blue = (uint8_t) (20 * t * t * t);

    // At night a hint of orange, as bright as the day's glow would be in red
    if (screen.isNight()) {
        return Screen::nightOrange((uint8_t) ((77 * red + 150 * green + 29 * blue) >> 8));
    }

    return screen.canvas->color565(red, green, blue);
}

static void draw_glow() {
    const float toZenith = (90 + 50.0f / 60) * (float) M_PI / 180;     // From the Sun to every zenith
    const int32_t towardsSun = rising ? -1 : 1;

    for (int32_t step = 0; step <= RADIUS; step++) {
        const int32_t y = MIDDLE_Y + towardsSun * step;
        const float fromZenith = (float) step / (float) SCALE;
        const float inBlock = 90 + 50.0f / 60 - fromZenith;

        if (inBlock < SUN_GLOW_REACH) {
            screen.canvas->drawFastHLine(BLOCK_LEFT, y, BLOCK_WIDTH, sun_glow_colour(inBlock));
        }

        for (int32_t out = 1; out <= RADIUS; out++) {
            const float radius = sqrtf((float) (out * out + step * step));

            if (radius > (float) RADIUS) {
                break;
            }

            // The angle from the cap's direction to the Sun, straight towards the edge
            const float distance = radius / (float) SCALE * (float) M_PI / 180;
            const float towards = (float) step / radius;
            const float cosine = cosf(distance) * cosf(toZenith) + sinf(distance) * sinf(toZenith) * towards;
            const float fromSun = acosf(cosine > 1 ? 1 : cosine < -1 ? -1 : cosine) * 180 / (float) M_PI;

            if (fromSun < SUN_GLOW_REACH) {
                const uint16_t colour = sun_glow_colour(fromSun);
                screen.canvas->drawPixel(BLOCK_RIGHT + out, y, colour);
                screen.canvas->drawPixel(BLOCK_LEFT - out, y, colour);
            }
        }
    }
}

void TwilightSky::draw() {
    rising = sunrise;

    screen.clearFullScreen();

    if (!computed) {
        print_date(julianDay, sunrise);
        screen.print("\nThe ephemeris does\nnot cover the day");
        screen.updateFullScreen();
        return;
    }

    // The chosen asterism's name in place of the date; let go of if the day has moved it off the chart
    const unsigned long started = millis();
    measure_asterisms();
    selected = on_chart(selected) ? selected : -1;

    if (selected >= 0) {
        screen.print(asterism_name((uint16_t) selected));
    } else {
        print_date(julianDay, sunrise);
    }

    draw_glow();
    draw_outline();
    trace_asterism_lines(draw_asterism_line, &selected);
    trace_asterism_lines(draw_chosen_line, &selected);

    if (sky->moonFound) {
        draw_moon_path();
    }

    draw_bodies();
    LOG_STATUS("Twilight sky drawn in %lu ms", millis() - started);
    screen.updateFullScreen();
}
