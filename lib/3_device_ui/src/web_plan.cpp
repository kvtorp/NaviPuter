//
// The plan edited from the web view (todo 4.4; the user, 2026-12-27: the same options as on the device, info/web-view.md):
// a new plan for now at the origin, for another time and place, or of bodies only; a body added or taken out; a body
// into or out of the plan from the sky, as Enter on the planisphere does it; the plan cleared. Each by the device's
// own ObservationPlan, its checks the device's; the page asks, and is answered with the plan as it then is
//
//     GET  /api/plan                  the plan: its time and place, its bodies placed there, the places it can take
//     POST /api/plan?do=new&when=now                          now at the origin
//                       &when=then&date=&time=&place=origin|destination|fix|waypoint[&waypoint=<number>]
//                       &when=none                            bodies only
//          /api/plan?do=add&body=<number>, do=remove&body=, do=clear
//          /api/plan?do=toggle&body=[&jd=&lat=&lon=][&replace=1]   as the planisphere's Enter, the sky as /api/sky's
//     GET  /api/bodies                every body the navigator can choose, by number, name and kind
//     GET  /api/waypoints             the waypoints a plan can be made at: number, name, place
//

#include "device_ui.h"
#include <web_server.h>
#include <observation_plan.h>
#include <stars_calc.h>
#include <ephemeris_files.h>
#include <places.h>
#include <waypoint_types.h>
#include <waypoints.h>
#include <device_clock.h>
#include <persistence.h>
#include <calendar.h>
#include <logging.h>
#include <self_test.h>
#include <cJSON.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static constexpr double PLAN_DEGREES = 180.0 / M_PI;

// Text as the inside of a JSON string: a quote, a backslash or a control character made a question mark
static void plan_plain(char *out, const size_t size, const char *text) {
    size_t at = 0;

    for (const char *c = text; *c != '\0' && at + 1 < size; c++) {
        out[at++] = *c == '"' || *c == '\\' || (uint8_t) *c < 0x20 ? '?' : *c;
    }

    out[at] = '\0';
}

static const char *plan_kind(const uint8_t body) {
    if (IS_STAR(body)) {
        return "star";
    }

    return body == SOLAR_SUN ? "sun" : body == SOLAR_MOON ? "moon" : "planet";
}

static const char *place_word(const plan_place_t place) {
    switch (place) {
        case PLAN_PLACE_ORIGIN: return "origin";
        case PLAN_PLACE_DESTINATION: return "destination";
        case PLAN_PLACE_FIX: return "fix";
        case PLAN_PLACE_WAYPOINT: return "waypoint";
        default: return "";
    }
}

// Whether the navigator can choose a body: a star of the catalogue, or the Sun, the Moon or a planet
static bool choosable(const uint8_t body) {
    if (IS_STAR(body)) {
        return (uint32_t) (body - STAR_BIT) < starNames.countStars();
    }

    return IS_SOLAR(body) && solar_used(body) && body < starNames.countSolarBodies();
}


// ************** The changes, each as the device's own pages make it

// A new plan for a situation, or for none; false, with why, if it could not be written
static bool new_plan(const plan_situation_t &situation, const char **why) {
    const bool made = observationPlan.create(situation);
    observationPlan.end();

    if (!made) {
        LOG_ERROR("ER2020", "Web: a new plan could not be made");
        *why = "The plan could not be made";
        return false;
    }

    LOG_STATUS("Web: a new plan, %s", situation.known ? situation.placeName.buffer : "bodies only");
    return true;
}

/*
 * ORIGIN, DESTINATION or FIX, read from the waypoint file by name, as Places finds them through the name index, which
 * the web view's boot does not build (its heap is WiFi's); a navigator's name is never one of theirs
 */
position_p web_place(const char *name) {
    position_p found;
    waypoint_t waypoint;
    const bool opened = mainWaypoints.begin();
    bool seen = false;

    for (uint32_t slot = 0; opened && !seen && slot < mainWaypoints.slotCount(); slot++) {
        seen = mainWaypoints.get(slot, &waypoint) && !waypoint.deleted &&
               strncmp(waypoint.name.buffer, name, FILE_STRING_LENGTH) == 0;
    }

    mainWaypoints.end();

    if (seen) {
        found.position = waypoint.position;
        found.provenance = waypoint.provenance == WAYPOINT_CALCULATED ? CALCULATED : PROVIDED;
    }

    return found;
}

// Now at the origin, as situation_here_and_now makes it; false without an origin
bool web_here_and_now(plan_situation_t *situation) {
    const position_p origin = web_place(ORIGIN_WAYPOINT);

    if (origin.provenance == NOT_SET) {
        return false;
    }

    *situation = plan_situation_t();
    situation->known = true;
    situation->time = get_now();
    situation->place = PLAN_PLACE_ORIGIN;
    strncpy(situation->placeName.buffer, ORIGIN_WAYPOINT, FILE_STRING_LENGTH);
    situation->position = origin.position;
    return true;
}

bool web_plan_now(const char **why) {
    plan_situation_t situation;

    if (!web_here_and_now(&situation)) {
        *why = "No origin set: choose another place";
        return false;
    }

    return new_plan(situation, why);
}

bool web_plan_bodies_only(const char **why) {
    return new_plan(plan_situation_t(), why);
}

// The waypoint of a number, not deleted; false if there is none
static bool waypoint_numbered(const uint32_t number, waypoint_t *found) {
    const bool opened = mainWaypoints.begin();
    bool seen = false;

    for (uint32_t slot = 0; opened && !seen && slot < mainWaypoints.slotCount(); slot++) {
        seen = mainWaypoints.get(slot, found) && !found->deleted && found->number == number;
    }

    mainWaypoints.end();
    return seen;
}

bool web_plan_then(const timepoint_t &time, const plan_place_t place, const uint32_t waypoint, const char **why) {
    plan_situation_t situation;
    situation.known = true;
    situation.time = time;
    situation.place = place;

    if (place == PLAN_PLACE_WAYPOINT) {
        waypoint_t found;

        if (!waypoint_numbered(waypoint, &found)) {
            *why = "No such waypoint";
            return false;
        }

        situation.placeName = found.name;
        situation.position = found.position;
        return new_plan(situation, why);
    }

    const char *name = place == PLAN_PLACE_ORIGIN ? ORIGIN_WAYPOINT :
                       place == PLAN_PLACE_DESTINATION ? DESTINATION_WAYPOINT : FIX_WAYPOINT;
    const position_p position = web_place(name);

    if (position.provenance == NOT_SET) {
        *why = "Not set: choose another place";
        return false;
    }

    strncpy(situation.placeName.buffer, name, FILE_STRING_LENGTH);
    situation.position = position.position;
    return new_plan(situation, why);
}

bool web_plan_add(const uint8_t body, const char **why) {
    if (!choosable(body)) {
        *why = "No such body";
        return false;
    }

    planned_body_t added;
    const bool opened = observationPlan.begin();
    const bool saved = opened && observationPlan.add(body, Persistence.getHeightOfEye(), &added);
    observationPlan.end();

    if (!opened) {
        *why = "No plan: make one first";
        return false;
    }

    if (!saved) {
        LOG_ERROR("ER2021", "Web: body %u could not be added to the plan", (unsigned) body);
        *why = "The body could not be added";
        return false;
    }

    LOG_STATUS("Web: %s added to the plan", starNames.getName(body).buffer);
    return true;
}

bool web_plan_remove(const uint8_t body, const char **why) {
    const bool opened = observationPlan.begin();
    const bool removed = opened && observationPlan.remove(body);
    observationPlan.end();

    if (!opened) {
        *why = "No plan";
        return false;
    }

    if (!removed) {
        LOG_ERROR("ER2022", "Web: body %u could not be taken out of the plan", (unsigned) body);
        *why = "The body could not be taken out";
        return false;
    }

    LOG_STATUS("Web: %s taken out of the plan", starNames.getName(body).buffer);
    return true;
}

bool web_plan_clear(const char **why) {
    const bool cleared = observationPlan.clear();

    if (!cleared) {
        LOG_ERROR("ER2023", "Web: the plan could not be cleared");
        *why = "The plan could not be cleared";
        return false;
    }

    LOG_STATUS("Web: the plan cleared");
    return true;
}

// Whether the plan holds a body
static bool holds(const uint8_t body) {
    bool held = false;

    if (!observationPlan.begin()) {
        return false;
    }

    for (uint32_t n = 0; !held && n < observationPlan.count(); n++) {
        planned_body_t planned;
        held = observationPlan.get(n, &planned) && planned.body == body;
    }

    observationPlan.end();
    return held;
}

/*
 * A body into the plan or out of it, from the sky, as the planisphere's Enter: the plan's own sky toggles it in the
 * plan, one made for now at the origin if there is none. Another sky (given: another time or place, or the plan
 * without one) toggles it in a bodies-only plan, as the device's given skies do: one for a time and place with
 * bodies is replaced only when replace says so, else the question is given and nothing changes
 */
web_toggle_t web_plan_toggle(const uint8_t body, const bool given, const bool replace, char *question,
                             const size_t size, const char **why) {
    if (!choosable(body)) {
        *why = "No such body";
        return WEB_TOGGLE_FAILED;
    }

    const bool opened = observationPlan.begin();
    const plan_situation_t current = opened ? observationPlan.situation() : plan_situation_t();
    const uint32_t bodies = opened ? observationPlan.count() : 0;
    observationPlan.end();

    // The plan's own sky is only one with a time and place; without, the sky shown is now at the origin, given
    const bool own = !given && opened && current.known;

    if (!given && !opened && !web_plan_now(why)) {
        return WEB_TOGGLE_FAILED;
    }

    if (!own && opened && current.known && bodies > 0 && !replace) {
        snprintf(question, size,
                 "The plan is for %04lu-%02lu-%02lu %02lu:%02lu with %lu %s. Replace it with a bodies-only plan?",
                 (unsigned long) current.time.year, (unsigned long) current.time.month,
                 (unsigned long) current.time.day, (unsigned long) current.time.hour,
                 (unsigned long) current.time.minute, (unsigned long) bodies, bodies == 1 ? "body" : "bodies");
        return WEB_TOGGLE_ASKS;
    }

    if (!own && (given || opened) && (!opened || current.known) && !web_plan_bodies_only(why)) {
        return WEB_TOGGLE_FAILED;
    }

    const bool changed = holds(body) ? web_plan_remove(body, why) : web_plan_add(body, why);
    return changed ? WEB_TOGGLE_DONE : WEB_TOGGLE_FAILED;
}


// ************** The answers

// A place the plan can be made at: whether it is set, and where
static void reply_place(const char *name, const position_p &position, const bool last) {
    char line[128];
    snprintf(line, sizeof(line), "\"%s\":{\"set\":%s,\"latitude\":%.5f,\"longitude\":%.5f}%s", name,
             position.provenance != NOT_SET ? "true" : "false", position.position.latitude,
             position.position.longitude, last ? "" : ",");
    web_reply(line);
}

// The plan as it is, with the device's time now and the places a new plan can take
static void send_plan_state() {
    const bool exists = observationPlan.exists();
    const bool opened = observationPlan.begin();
    plan_situation_t situation = opened ? observationPlan.situation() : plan_situation_t();
    const uint32_t count = opened ? observationPlan.count() : 0;
    timepoint_t now = get_now();
    compute_julian_date(&now);

    if (situation.known) {
        compute_julian_date(&situation.time);
    }

    char place[FILE_STRING_LENGTH + 1];
    plan_plain(place, sizeof(place), situation.placeName.buffer);
    char line[400];
    snprintf(line, sizeof(line),
             "{\"exists\":%s,\"readable\":%s,\"known\":%s,\"time\":\"%04lu-%02lu-%02lu %02lu:%02lu:%02lu\","
             "\"julianDate\":%.6f,\"place\":\"%s\",\"placeName\":\"%s\",\"latitude\":%.5f,\"longitude\":%.5f,"
             "\"now\":\"%04lu-%02lu-%02lu %02lu:%02lu:%02lu\",\"heightOfEye\":%.2f,\"bodies\":[",
             exists ? "true" : "false", opened ? "true" : "false", situation.known ? "true" : "false",
             (unsigned long) situation.time.year, (unsigned long) situation.time.month,
             (unsigned long) situation.time.day, (unsigned long) situation.time.hour,
             (unsigned long) situation.time.minute, (unsigned long) situation.time.second,
             situation.known ? situation.time.julianDate : 0.0, place_word(situation.place), place,
             situation.position.latitude, situation.position.longitude, (unsigned long) now.year,
             (unsigned long) now.month, (unsigned long) now.day, (unsigned long) now.hour, (unsigned long) now.minute,
             (unsigned long) now.second, Persistence.getHeightOfEye());
    web_reply_begin("application/json");
    web_reply(line);

    for (uint32_t n = 0; n < count; n++) {
        planned_body_t body;
        const bool read = observationPlan.get(n, &body);
        // An unplaced body's altitude is not a number, which JSON has no word for
        const bool placed = read && body.placed && isfinite(body.altitude) && isfinite(body.azimuth);
        char name[FILE_STRING_LENGTH + 1];
        plan_plain(name, sizeof(name), read ? starNames.getName(body.body).buffer : "Not readable");
        snprintf(line, sizeof(line),
                 "%s{\"body\":%u,\"name\":\"%s\",\"kind\":\"%s\",\"readable\":%s,\"placed\":%s,\"altitude\":%.3f,"
                 "\"azimuth\":%.3f}", n > 0 ? "," : "", read ? (unsigned) body.body : 0u, name,
                 read ? plan_kind(body.body) : "", read ? "true" : "false", placed ? "true" : "false",
                 placed ? body.altitude * PLAN_DEGREES : 0.0, placed ? body.azimuth * PLAN_DEGREES : 0.0);
        web_reply(line);
    }

    observationPlan.end();
    web_reply("],\"places\":{");
    reply_place("origin", web_place(ORIGIN_WAYPOINT), false);
    reply_place("destination", web_place(DESTINATION_WAYPOINT), false);
    reply_place("fix", web_place(FIX_WAYPOINT), true);
    web_reply("}}");
    web_reply_end();
}

// A time as the page gives it, "2026-12-27" and "18:30" or "18:30:15", the hours past 24 the days after
bool web_parse_time(const char *date, const char *clock, timepoint_t *time) {
    unsigned long year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    const int dated = sscanf(date, "%lu-%lu-%lu", &year, &month, &day);
    const int clocked = sscanf(clock, "%lu:%lu:%lu", &hour, &minute, &second);

    if (dated != 3 || clocked < 2 || year < 1900 || year > 2200 || month < 1 || month > 12 || day < 1 ||
        day > days_in_month(year, month) || hour > 47 || minute > 59 || second > 59) {
        return false;
    }

    *time = timepoint_t();
    time->year = year;
    time->month = month;
    time->day = day + hour / 24;
    time->hour = hour % 24;
    time->minute = minute;
    time->second = second;
    normalise_date(&time->year, &time->month, &time->day);
    return true;
}

static plan_place_t parse_place(const char *text) {
    return strcmp(text, "origin") == 0 ? PLAN_PLACE_ORIGIN :
           strcmp(text, "destination") == 0 ? PLAN_PLACE_DESTINATION :
           strcmp(text, "fix") == 0 ? PLAN_PLACE_FIX :
           strcmp(text, "waypoint") == 0 ? PLAN_PLACE_WAYPOINT : PLAN_PLACE_NONE;
}

// A POST's new plan, by when=
static bool post_new(const char **why) {
    char when[8] = {};
    web_argument("when", when, sizeof(when));

    if (strcmp(when, "now") == 0) {
        return web_plan_now(why);
    }

    if (strcmp(when, "none") == 0) {
        return web_plan_bodies_only(why);
    }

    char date[16] = {};
    char clock[16] = {};
    char placeText[16] = {};
    char number[16] = {};
    timepoint_t time;
    web_argument("date", date, sizeof(date));
    web_argument("time", clock, sizeof(clock));
    web_argument("place", placeText, sizeof(placeText));
    web_argument("waypoint", number, sizeof(number));
    const plan_place_t place = parse_place(placeText);

    if (strcmp(when, "then") != 0) {
        *why = "when= is now, then or none";
        return false;
    }

    if (!web_parse_time(date, clock, &time)) {
        *why = "Not a date and time";
        return false;
    }

    if (place == PLAN_PLACE_NONE) {
        *why = "place= is origin, destination, fix or waypoint";
        return false;
    }

    return web_plan_then(time, place, (uint32_t) strtoul(number, nullptr, 10), why);
}

/*
 * /api/plan: GET the plan; POST a change, answered with the plan as it then is, or with a question, nothing changed,
 * when the change replaces a plan and the page has not said replace=1, or with why it could not be made
 */
static void send_plan() {
    if (!web_posted()) {
        send_plan_state();
        return;
    }

    char what[8] = {};
    char bodyText[8] = {};
    char replaceText[4] = {};
    web_argument("do", what, sizeof(what));
    web_argument("body", bodyText, sizeof(bodyText));
    web_argument("replace", replaceText, sizeof(replaceText));
    const unsigned long number = strtoul(bodyText, nullptr, 10);
    const uint8_t body = bodyText[0] != '\0' && number < 256 ? (uint8_t) number : NO_BODY;
    const char *why = "do= is new, add, remove, toggle or clear";
    bool done = false;

    if (strcmp(what, "new") == 0) {
        done = post_new(&why);
    } else if (strcmp(what, "add") == 0) {
        done = web_plan_add(body, &why);
    } else if (strcmp(what, "remove") == 0) {
        done = web_plan_remove(body, &why);
    } else if (strcmp(what, "clear") == 0) {
        done = web_plan_clear(&why);
    } else if (strcmp(what, "toggle") == 0) {
        char jd[4] = {};
        char lat[4] = {};
        const bool given = web_argument("jd", jd, sizeof(jd)) || web_argument("lat", lat, sizeof(lat));
        char question[160] = {};
        const web_toggle_t toggled = web_plan_toggle(body, given, strcmp(replaceText, "1") == 0, question,
                                                     sizeof(question), &why);

        if (toggled == WEB_TOGGLE_ASKS) {
            char line[220];
            snprintf(line, sizeof(line), "{\"question\":\"%s\"}", question);
            web_reply_begin("application/json");
            web_reply(line);
            web_reply_end();
            return;
        }

        done = toggled == WEB_TOGGLE_DONE;
    }

    if (!done) {
        web_reply_error(409, why);
        return;
    }

    send_plan_state();
}

// /api/bodies: every body the navigator can choose, the solar system's first, then the stars by number
static void send_bodies() {
    web_reply_begin("application/json");
    web_reply("[");
    bool first = true;
    char line[96];

    for (uint32_t n = 0; n < 256; n++) {
        const uint8_t body = (uint8_t) n;

        if (!choosable(body)) {
            continue;
        }

        char name[FILE_STRING_LENGTH + 1];
        plan_plain(name, sizeof(name), starNames.getName(body).buffer);
        snprintf(line, sizeof(line), "%s{\"body\":%u,\"name\":\"%s\",\"kind\":\"%s\"}", first ? "" : ",",
                 (unsigned) body, name, plan_kind(body));
        web_reply(line);
        first = false;
    }

    web_reply("]");
    web_reply_end();
}

// /api/waypoints: the waypoints a plan can be made at, as the device's waypoint chooser has them: named, not deleted,
// not a route's own
static void send_waypoints() {
    const bool opened = mainWaypoints.begin();
    web_reply_begin("application/json");
    web_reply("[");
    bool first = true;
    char line[128];

    for (uint32_t slot = 0; opened && slot < mainWaypoints.slotCount(); slot++) {
        waypoint_t waypoint;

        // The origin, destination and fix are chosen as such
        const char *given = waypoint.name.buffer;
        const bool read = mainWaypoints.get(slot, &waypoint);

        if (!read || waypoint.deleted || waypoint.routeOnly || given[0] == '\0' || strcmp(given, ORIGIN_WAYPOINT) == 0 ||
            strcmp(given, DESTINATION_WAYPOINT) == 0 || strcmp(given, FIX_WAYPOINT) == 0) {
            continue;
        }

        char name[FILE_STRING_LENGTH + 1];
        plan_plain(name, sizeof(name), waypoint.name.buffer);
        snprintf(line, sizeof(line), "%s{\"number\":%lu,\"name\":\"%s\",\"latitude\":%.5f,\"longitude\":%.5f}",
                 first ? "" : ",", (unsigned long) waypoint.number, name, waypoint.position.latitude,
                 waypoint.position.longitude);
        web_reply(line);
        first = false;
    }

    mainWaypoints.end();
    web_reply("]");
    web_reply_end();
}

void web_plan_routes() {
    web_route("/api/plan", send_plan);
    web_route("/api/bodies", send_bodies);
    web_route("/api/waypoints", send_waypoints);
}


// ************** The self test

// /api/plan captured and parsed; nullptr if it did not fit or parse
static cJSON *captured_plan(char *buffer, const size_t size) {
    web_capture(buffer, size);
    send_plan_state();
    const bool fitted = web_capture_end();
    return fitted ? cJSON_Parse(buffer) : nullptr;
}

static int plan_body_count(const cJSON *plan) {
    return cJSON_GetArraySize(cJSON_GetObjectItem(plan, "bodies"));
}

/*
 * The plan's changes as the page asks for them, on the self test's own plan: a bodies-only plan, a body added, toggled
 * out and in again, a timed plan's replacement asked before it is made, the plan cleared; each read back by /api/plan
 */
void test_web_plan(self_test_t *test) {
    static char buffer[4096];
    const char *why = "";
    const uint8_t star = STAR(0);
    char question[160] = {};

    check_true(test, "plan: a bodies-only plan made", web_plan_bodies_only(&why));
    check_true(test, "plan: the Sun added", web_plan_add(SOLAR_SUN, &why));
    check_true(test, "plan: no such body refused", !web_plan_add(NO_BODY, &why));
    cJSON *plan = captured_plan(buffer, sizeof(buffer));
    check_true(test, "/api/plan: bodies only, one body", plan != nullptr &&
               cJSON_IsFalse(cJSON_GetObjectItem(plan, "known")) && plan_body_count(plan) == 1);
    cJSON_Delete(plan);

    check_true(test, "plan: toggled from a given sky, the first star in",
               web_plan_toggle(star, true, false, question, sizeof(question), &why) == WEB_TOGGLE_DONE);
    check_true(test, "plan: toggled again, out", web_plan_toggle(star, true, false, question, sizeof(question),
                                                                 &why) == WEB_TOGGLE_DONE && !holds(star));

    plan_situation_t situation;
    const bool origin = web_here_and_now(&situation);

    if (origin) {
        check_true(test, "plan: one for now at the origin", web_plan_now(&why));
        check_true(test, "plan: the plan's own sky toggles in it",
                   web_plan_toggle(SOLAR_MOON, false, false, question, sizeof(question), &why) == WEB_TOGGLE_DONE);
        check_true(test, "plan: a given sky asks before a timed plan is replaced",
                   web_plan_toggle(star, true, false, question, sizeof(question), &why) == WEB_TOGGLE_ASKS &&
                   strstr(question, "Replace") != nullptr && holds(SOLAR_MOON));
        check_true(test, "plan: replaced when told so, the star its only body",
                   web_plan_toggle(star, true, true, question, sizeof(question), &why) == WEB_TOGGLE_DONE &&
                   holds(star) && !holds(SOLAR_MOON));
        plan = captured_plan(buffer, sizeof(buffer));
        check_true(test, "/api/plan: the replacement bodies only", plan != nullptr &&
                   cJSON_IsFalse(cJSON_GetObjectItem(plan, "known")) && plan_body_count(plan) == 1);
        cJSON_Delete(plan);
    } else {
        test_note(test, "plan: no origin, the timed plans not tested");
    }

    timepoint_t time;
    check_true(test, "plan: a time past midnight the day after",
               web_parse_time("2026-12-31", "25:10", &time) && time.year == 2027 && time.day == 1 && time.hour == 1);
    check_true(test, "plan: a plain time taken", web_parse_time("2026-12-27", "19:00", &time) && time.day == 27 &&
               time.hour == 19 && time.second == 0);
    check_true(test, "plan: not a date refused", !web_parse_time("2026-13-01", "10:00", &time) &&
               !web_parse_time("2026-02-30", "10:00", &time));
    check_true(test, "plan: cleared", web_plan_clear(&why) && !observationPlan.exists());
}
