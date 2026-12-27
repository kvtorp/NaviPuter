//
// The web view's planisphere (todo 4.4, info/web-view.md): the sky placed on the device, with the code its own
// planisphere uses, for the page to draw large: every body above the sea horizon with its sextant altitude and
// azimuth, the asterisms, and which bodies the plan holds. Read only; the plan is changed on the device
//

#include "device_ui.h"
#include <web_server.h>
#include <observation_plan.h>
#include <stars_calc.h>
#include <ephemeris_files.h>
#include <places.h>
#include <geodesy.h>
#include <device_clock.h>
#include <persistence.h>
#include <logging.h>
#include <self_test.h>
#include <cJSON.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <memory>
#include <new>

static constexpr double SKY_DEGREES = 180.0 / M_PI;

// The asked situation's limits: the page's time steps stay within the data; a latitude or longitude out of range is
// not a place
static constexpr double SKY_MOST_LATITUDE = 90.0;
static constexpr double SKY_MOST_LONGITUDE = 180.0;

static const char *body_kind(const uint8_t body) {
    if (IS_STAR(body)) {
        return "star";
    }

    return body == SOLAR_SUN ? "sun" : body == SOLAR_MOON ? "moon" : "planet";
}

// A name as JSON text: a quote, a backslash or a control character, which no body's name has, made a question mark
static void sky_plain(char *out, const size_t size, const char *text) {
    size_t at = 0;

    for (const char *c = text; *c != '\0' && at + 1 < size; c++) {
        out[at++] = *c == '"' || *c == '\\' || (uint8_t) *c < 0x20 ? '?' : *c;
    }

    out[at] = '\0';
}

/*
 * The situation the sky is for: the plan's when it has one, else now at the origin; then ?jd= for another time, and
 * ?lat= and ?lon= together for another place. False, with why, if there is none
 */
static bool sky_situation(plan_situation_t *situation, const char **from, const char **why) {
    *situation = plan_situation_t();
    *from = "plan";
    *why = "";

    const bool planned = observationPlan.begin();

    if (planned) {
        *situation = observationPlan.situation();
        observationPlan.end();
    }

    if (!situation->known) {
        const position_p origin = web_place(ORIGIN_WAYPOINT);
        *from = "now at the origin";

        if (origin.provenance == NOT_SET) {
            *why = "No plan with a time and place, and no origin: set one on the device";
            return false;
        }

        situation->known = true;
        situation->time = get_now();
        situation->place = PLAN_PLACE_ORIGIN;
        strncpy(situation->placeName.buffer, "ORIGIN", FILE_STRING_LENGTH);
        situation->position = origin.position;
    }

    char text[32] = {};

    if (web_argument("jd", text, sizeof(text))) {
        const double julianDate = strtod(text, nullptr);

        if (!(julianDate > 2400000.0 && julianDate < 2500000.0)) {
            *why = "That time is not one the device can place bodies for";
            return false;
        }

        situation->time = time_at(julianDate);
        *from = "asked";
    }

    // The device's time never set: no sky to place
    if (situation->time.year == 0) {
        *why = "The device's time is not set: set it in State";
        return false;
    }

    char latitude[32] = {};
    char longitude[32] = {};

    if (web_argument("lat", latitude, sizeof(latitude)) && web_argument("lon", longitude, sizeof(longitude))) {
        const double lat = strtod(latitude, nullptr);
        const double lon = strtod(longitude, nullptr);

        if (fabs(lat) > SKY_MOST_LATITUDE || fabs(lon) > SKY_MOST_LONGITUDE) {
            *why = "That is not a place on the earth";
            return false;
        }

        situation->position = position_at_lat_lon(lat, lon);
        situation->place = PLAN_PLACE_NONE;
        strncpy(situation->placeName.buffer, "ASKED", FILE_STRING_LENGTH);
        *from = "asked";
    }

    return true;
}

// Which bodies the plan holds, by number
static void planned_bodies(bool planned[256]) {
    memset(planned, 0, 256);

    if (!observationPlan.begin()) {
        return;
    }

    for (uint32_t n = 0; n < observationPlan.count(); n++) {
        planned_body_t body;

        if (observationPlan.get(n, &body)) {
            planned[body.body] = true;
        }
    }

    observationPlan.end();
}

// Each asterism piece, as it is traced: written at once, so that no list of them is kept
static bool firstPiece = true;

static void reply_piece(const float altitude1, const float azimuth1, const float altitude2, const float azimuth2,
                        void *context) {
    char line[64];
    snprintf(line, sizeof(line), "%s[%.2f,%.2f,%.2f,%.2f]", firstPiece ? "" : ",", altitude1 * SKY_DEGREES,
             azimuth1 * SKY_DEGREES, altitude2 * SKY_DEGREES, azimuth2 * SKY_DEGREES);
    web_reply(line);
    firstPiece = false;
}

/*
 * /api/sky: the bodies above the sea horizon for the height of eye, their sextant altitudes and azimuths, kinds and
 * names, those in the plan marked; then the asterisms' pieces, altitude and azimuth of each end, degrees
 */
static void send_sky() {
    plan_situation_t situation;
    const char *from = "";
    const char *why = "";

    if (!sky_situation(&situation, &from, &why)) {
        web_reply_error(409, why);
        return;
    }

    std::unique_ptr<planned_body_t[]> bodies(new (std::nothrow) planned_body_t[SKY_MAX_BODIES]);

    if (bodies == nullptr) {
        LOG_ERROR("ER2018", "Web: no memory for the sky's bodies");
        web_reply_error(503, "No memory for the sky");
        return;
    }

    static bool planned[256];
    planned_bodies(planned);
    compute_julian_date(&situation.time);
    const double heightOfEye = Persistence.getHeightOfEye();
    const uint32_t count = list_bodies_above_horizon(situation, heightOfEye, bodies.get(), SKY_MAX_BODIES);

    char place[FILE_STRING_LENGTH + 1];
    sky_plain(place, sizeof(place), situation.placeName.buffer);
    char line[320];
    snprintf(line, sizeof(line),
             "{\"situation\":{\"from\":\"%s\",\"julianDate\":%.6f,\"time\":\"%04lu-%02lu-%02lu %02lu:%02lu:%02lu\","
             "\"place\":\"%s\",\"latitude\":%.5f,\"longitude\":%.5f},\"heightOfEye\":%.2f,\"bodies\":[",
             from, situation.time.julianDate, (unsigned long) situation.time.year, (unsigned long) situation.time.month,
             (unsigned long) situation.time.day, (unsigned long) situation.time.hour,
             (unsigned long) situation.time.minute, (unsigned long) situation.time.second, place,
             situation.position.latitude, situation.position.longitude, heightOfEye);
    web_reply_begin("application/json");
    web_reply(line);

    for (uint32_t n = 0; n < count; n++) {
        const planned_body_t &b = bodies[n];
        const file_string name = starNames.getName(b.body);
        char plain[FILE_STRING_LENGTH + 1];
        sky_plain(plain, sizeof(plain), name.buffer);
        snprintf(line, sizeof(line),
                 "%s{\"body\":%u,\"name\":\"%s\",\"kind\":\"%s\",\"altitude\":%.3f,\"azimuth\":%.3f,\"planned\":%s}",
                 n > 0 ? "," : "", (unsigned) b.body, plain, body_kind(b.body), b.altitude * SKY_DEGREES,
                 b.azimuth * SKY_DEGREES, planned[b.body] ? "true" : "false");
        web_reply(line);
    }

    web_reply("],\"asterisms\":[");
    firstPiece = true;
    trace_asterisms(situation, reply_piece, nullptr);
    web_reply("]}");
    web_reply_end();
    LOG_STATUS("Web: the sky, %lu bodies, from %s", (unsigned long) count, from);
}

void web_sky_routes() {
    web_route("/api/sky", send_sky);
}


// ************** The self test

/*
 * /api/sky against list_bodies_above_horizon for the same situation: as many bodies, each above the horizon with an
 * azimuth in [0, 360), a name and a kind. Nothing to test without a situation
 */
void test_web_sky(self_test_t *test) {
    plan_situation_t situation;
    const char *from = "";
    const char *why = "";

    if (!sky_situation(&situation, &from, &why)) {
        test_note(test, "/api/sky: no situation, not tested: %s", why);
        return;
    }

    static constexpr size_t SKY_JSON_SIZE = 32000;
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[SKY_JSON_SIZE]);
    std::unique_ptr<planned_body_t[]> bodies(new (std::nothrow) planned_body_t[SKY_MAX_BODIES]);

    if (!check_true(test, "/api/sky: memory for the answer", buffer != nullptr && bodies != nullptr)) {
        return;
    }

    const uint32_t count = list_bodies_above_horizon(situation, Persistence.getHeightOfEye(), bodies.get(),
                                                     SKY_MAX_BODIES);
    bodies.reset();

    web_capture(buffer.get(), SKY_JSON_SIZE);
    send_sky();
    const bool fitted = web_capture_end();
    check_true(test, "/api/sky: the answer captured whole", fitted);

    // Counted in the text, as the voyage's is: a tree of every piece takes more heap than there is beside the buffer
    uint32_t listed = 0;
    uint32_t sound = 0;
    const char *text = buffer.get();

    for (const char *at = strstr(text, "{\"body\":"); fitted && at != nullptr; at = strstr(at + 1, "{\"body\":")) {
        listed++;
        const char *end = strchr(at, '}');
        char one[160] = {};
        const size_t length = end != nullptr && (size_t) (end - at + 1) < sizeof(one) ? (size_t) (end - at + 1) : 0;
        memcpy(one, at, length);
        cJSON *body = length > 0 ? cJSON_Parse(one) : nullptr;
        const cJSON *altitude = cJSON_GetObjectItem(body, "altitude");
        const cJSON *azimuth = cJSON_GetObjectItem(body, "azimuth");
        const cJSON *name = cJSON_GetObjectItem(body, "name");
        sound += cJSON_IsNumber(altitude) && altitude->valuedouble > -2.0 && cJSON_IsNumber(azimuth) &&
                 azimuth->valuedouble >= 0 && azimuth->valuedouble < 360 && cJSON_IsString(name) &&
                 name->valuestring[0] != '\0' ? 1 : 0;
        cJSON_Delete(body);
    }

    check_true(test, "/api/sky: as many bodies as are above the horizon", fitted && listed == count && count > 0);
    check_true(test, "/api/sky: each body above the horizon, with an azimuth and a name", sound == listed);
    check_true(test, "/api/sky: the asterisms after the bodies",
               fitted && strstr(text, "],\"asterisms\":[") != nullptr && strcmp(text + strlen(text) - 2, "]}") == 0);
    test_note(test, "/api/sky: %lu bodies from %s, %u bytes", (unsigned long) count, from, (unsigned) strlen(text));
}
