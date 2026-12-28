//
// The twilight sky from the web view (the user, 2026-12-28; info/twilight-sky.md): the sausage of a sunset or a
// sunrise placed on the device, with the code its own chart uses, for the page to draw large. Seen at a scale where
// the figures can be read, it helps to find one's way on the device's small one.
//
//     GET /api/twilight[?date=YYYY-MM-DD][&rising=1]   the chart of the date's sunset, or sunrise; the device's date
//                                                      without one
//
// Each point in the chart's degrees (twilight_chart_point): x to the right of the block's northern end, y up from the
// zeniths' line; null for one off the chart
//

#include "device_ui.h"
#include <web_server.h>
#include <twilight_sky.h>
#include <observation_plan.h>
#include <stars_calc.h>
#include <ephemeris_files.h>
#include <angles.h>
#include <device_clock.h>
#include <logging.h>
#include <self_test.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <memory>
#include <new>

// A line from one part of the chart to another is drawn only if this short, degrees: as on the device's screen, 16 px
// at its 54 px for the reach
static constexpr double TWILIGHT_LONGEST_JUMP = 16.0 * TWILIGHT_REACH / 54;

// The latitudes whose sunset or sunrise zeniths are ticked along the block
static constexpr int8_t TWILIGHT_TICKS[] = { -60, -40, -20, 0, 20, 40, 60 };

static const char *part_name(const twilight_part_t part) {
    return part == TWILIGHT_NORTH_CAP ? "north" : part == TWILIGHT_SOUTH_CAP ? "south" : "block";
}

// A name as JSON text: a quote, a backslash or a control character, which no name has, made a question mark
static void twilight_plain(char *out, const size_t size, const char *text) {
    size_t at = 0;

    for (const char *c = text; *c != '\0' && at + 1 < size; c++) {
        out[at++] = *c == '"' || *c == '\\' || (uint8_t) *c < 0x20 ? '?' : *c;
    }

    out[at] = '\0';
}

// The bodies of a bodies-only plan, as the device's chart marks them; none for a plan for a time and place
static void twilight_planned(bool planned[256]) {
    memset(planned, 0, 256);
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

// The asterisms' pieces, as they are traced: written at once, so that no list of them is kept
typedef struct twilight_trace_t {
    const twilight_sky_t *sky;
    bool rising;
    bool first;
    uint32_t pieces;
} twilight_trace_t;

static void reply_twilight_piece(const uint16_t asterism, const float from[3], const float to[3], void *context) {
    twilight_trace_t &trace = *(twilight_trace_t *) context;
    twilight_point_t start;
    twilight_point_t end;
    const bool both = twilight_chart_point(*trace.sky, { from[0], from[1], from[2] }, trace.rising, &start) &&
                      twilight_chart_point(*trace.sky, { to[0], to[1], to[2] }, trace.rising, &end);
    const bool drawn = both && (start.part == end.part || (fabs(end.x - start.x) <= TWILIGHT_LONGEST_JUMP &&
                                                           fabs(end.y - start.y) <= TWILIGHT_LONGEST_JUMP));

    if (!drawn) {
        return;
    }

    char line[80];
    snprintf(line, sizeof(line), "%s[%u,%.2f,%.2f,%.2f,%.2f]", trace.first ? "" : ",", (unsigned) asterism, start.x,
             start.y, end.x, end.y);
    web_reply(line);
    trace.first = false;
    trace.pieces++;
}

// A point as JSON: its part and degrees, or null off the chart
static void point_text(char *text, const size_t size, const twilight_sky_t &sky, const Vector3D &direction,
                       const bool rising) {
    twilight_point_t point;

    if (!twilight_chart_point(sky, direction, rising, &point)) {
        snprintf(text, size, "null");
        return;
    }

    snprintf(text, size, "{\"part\":\"%s\",\"x\":%.2f,\"y\":%.2f}", part_name(point.part), point.x, point.y);
}

/*
 * The chart of a date's sunset or sunrise, written as the reply: the ends' latitudes, the latitudes' ticks, the stars
 * and the planets, the Moon's path by the hour, and the asterisms, their names and pieces. False if the ephemeris does
 * not cover the date, or there is no memory; nothing is written then
 */
static bool reply_twilight(const uint32_t year, const uint32_t month, const uint32_t day, const bool rising,
                           const char **why) {
    std::unique_ptr<twilight_sky_t> sky(new (std::nothrow) twilight_sky_t());

    if (sky == nullptr) {
        LOG_ERROR("ER2052", "Web: no memory for the twilight sky");
        *why = "No memory for the twilight sky";
        return false;
    }

    if (!compute_twilight_sky(year, month, day, sky.get())) {
        LOG_ERROR("ER2053", "Web: the twilight sky of %04lu-%02lu-%02lu not computed", (unsigned long) year,
                  (unsigned long) month, (unsigned long) day);
        *why = "The ephemeris does not cover the day";
        return false;
    }

    static bool planned[256];
    twilight_planned(planned);

    char line[200];
    snprintf(line, sizeof(line),
             "{\"date\":\"%04lu-%02lu-%02lu\",\"rising\":%s,\"reach\":%.1f,\"northEnd\":%.2f,\"southEnd\":%.2f,"
             "\"ticks\":[", (unsigned long) year, (unsigned long) month, (unsigned long) day, rising ? "true" : "false",
             TWILIGHT_REACH, rad2deg(declination_of(*sky, peel_end(*sky, true))),
             rad2deg(declination_of(*sky, peel_end(*sky, false))));
    web_reply_begin("application/json");
    web_reply(line);
    bool first = true;

    for (const int8_t latitude : TWILIGHT_TICKS) {
        Vector3D zenith = {};
        twilight_point_t point;

        if (!horizon_zenith(*sky, deg2rad(latitude), rising, &zenith) ||
            !twilight_chart_point(*sky, zenith, rising, &point)) {
            continue;
        }

        snprintf(line, sizeof(line), "%s{\"latitude\":%d,\"x\":%.2f}", first ? "" : ",", (int) latitude, point.x);
        web_reply(line);
        first = false;
    }

    web_reply("],\"bodies\":[");
    first = true;

    for (uint32_t n = 0; n < sky->bodyCount; n++) {
        const sky_body_place_t &place = sky->bodies[n];
        twilight_point_t point;

        if (!twilight_chart_point(*sky, place.direction, rising, &point)) {
            continue;
        }

        char name[FILE_STRING_LENGTH + 1];
        twilight_plain(name, sizeof(name), starNames.getName(place.body).buffer);
        snprintf(line, sizeof(line),
                 "%s{\"body\":%u,\"name\":\"%s\",\"kind\":\"%s\",\"planned\":%s,\"part\":\"%s\",\"x\":%.2f,"
                 "\"y\":%.2f}", first ? "" : ",", (unsigned) place.body, name, IS_STAR(place.body) ? "star" : "planet",
                 planned[place.body] ? "true" : "false", part_name(point.part), point.x, point.y);
        web_reply(line);
        first = false;
    }

    web_reply("],\"moon\":[");

    for (uint8_t hour = 0; sky->moonFound && hour <= TWILIGHT_MOON_HOURS; hour++) {
        char point[80];
        point_text(point, sizeof(point), *sky, sky->moon[hour], rising);
        snprintf(line, sizeof(line), "%s%s", hour > 0 ? "," : "", point);
        web_reply(line);
    }

    web_reply("],\"asterismNames\":[");

    for (uint16_t n = 0; n < asterism_count(); n++) {
        char name[64];
        twilight_plain(name, sizeof(name), asterism_name(n));
        snprintf(line, sizeof(line), "%s\"%s\"", n > 0 ? "," : "", name);
        web_reply(line);
    }

    web_reply("],\"pieces\":[");
    twilight_trace_t trace = { sky.get(), rising, true, 0 };
    trace_asterism_lines(reply_twilight_piece, &trace);
    web_reply("]}");
    web_reply_end();
    LOG_STATUS("Web: the twilight sky of %04lu-%02lu-%02lu %s, %lu pieces", (unsigned long) year,
               (unsigned long) month, (unsigned long) day, rising ? "sunrise" : "sunset", (unsigned long) trace.pieces);
    return true;
}

static void send_twilight() {
    char date[16] = {};
    char rising[8] = {};
    timepoint_t time = get_now();
    web_argument("rising", rising, sizeof(rising));

    if (web_argument("date", date, sizeof(date)) && !web_parse_time(date, "00:00:00", &time)) {
        web_reply_error(409, "Not a date: YYYY-MM-DD");
        return;
    }

    if (time.year == 0) {
        web_reply_error(409, "The device's time is not set: set it in State");
        return;
    }

    const char *why = "";

    if (!reply_twilight(time.year, time.month, time.day, strcmp(rising, "1") == 0, &why)) {
        web_reply_error(409, why);
    }
}

void web_twilight_routes() {
    web_route("/api/twilight", send_twilight);
}


// ************** The self test

/*
 * The sunset of midsummer 2026 as the page has it: whole, the stars and planets on the chart, each in a part, the
 * pole near the northern end's column, the asterisms after the bodies; and the sunrise beside it
 */
void test_web_twilight(self_test_t *test) {
    static constexpr size_t TWILIGHT_JSON_SIZE = 40000;
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[TWILIGHT_JSON_SIZE]);

    if (!check_true(test, "/api/twilight: memory for the answer", buffer != nullptr)) {
        return;
    }

    const char *why = "";
    web_capture(buffer.get(), TWILIGHT_JSON_SIZE);
    const bool replied = reply_twilight(2026, 6, 21, false, &why);
    const bool fitted = web_capture_end();
    const char *text = buffer.get();
    check_true(test, "/api/twilight: the sunset of 2026-06-21 answered whole", replied && fitted);

    uint32_t listed = 0;
    uint32_t parted = 0;

    for (const char *at = strstr(text, "{\"body\":"); fitted && at != nullptr; at = strstr(at + 1, "{\"body\":")) {
        listed++;
        const char *part = strstr(at, "\"part\":\"");
        parted += part != nullptr && (strncmp(part + 8, "block", 5) == 0 || strncmp(part + 8, "north", 5) == 0 ||
                                      strncmp(part + 8, "south", 5) == 0) ? 1 : 0;
    }

    check_true(test, "/api/twilight: most of the stars and planets on the chart", listed >= 40);
    check_true(test, "/api/twilight: each in a part of the chart", parted == listed);
    check_true(test, "/api/twilight: the date and the ends",
               fitted && strncmp(text, "{\"date\":\"2026-06-21\",\"rising\":false", 35) == 0 &&
               strstr(text, "\"northEnd\":65.") != nullptr);
    check_true(test, "/api/twilight: the Moon's path, the names and the pieces after the bodies",
               fitted && strstr(text, "],\"moon\":[") != nullptr &&
               strstr(text, "],\"asterismNames\":[\"") != nullptr && strstr(text, "],\"pieces\":[[") != nullptr &&
               strcmp(text + strlen(text) - 2, "]}") == 0);
    test_note(test, "/api/twilight: %lu bodies on the chart, %u bytes", (unsigned long) listed,
              (unsigned) strlen(text));

    web_capture(buffer.get(), TWILIGHT_JSON_SIZE);
    const bool rose = reply_twilight(2026, 6, 21, true, &why);
    const bool roseFitted = web_capture_end();
    check_true(test, "/api/twilight: the sunrise answered whole",
               rose && roseFitted && strstr(buffer.get(), "\"rising\":true") != nullptr);
}
