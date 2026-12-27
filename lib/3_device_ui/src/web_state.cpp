//
// The device's state seen and set from the web view (the user, 2026-12-27; info/web-view.md): now; the passage's course,
// speed, distance, duration and odometer; the settings, height of eye, index error, shape ratio, plan display, night,
// headings; the own variation. Each set as the device's own page sets it, with its range and its log line, and saved
//
//     GET  /api/state                      every value, with its provenance where it has one
//     POST /api/state?set=now&date=&time=
//                    ?set=course|speed|distance|duration|heightOfEye|shapeRatio&value=
//                    ?set=index&reading=          the sextant on the horizon, degrees, as 359.95
//                    ?set=planView&value=list|planisphere, set=night&value=0|1, set=headings&value=true|magnetic|compass
//                    ?set=variation&variation=&year=&change=&latitude=&longitude=&radius=   change in ' a year
//                    ?clear=course|speed|distance|duration|odometer|variation
//

#include "device_ui.h"
#include <web_server.h>
#include <persistence.h>
#include <device_clock.h>
#include <headings.h>
#include <places.h>
#include <logging.h>
#include <self_test.h>
#include <cJSON.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static constexpr double STATE_DEGREES = 180.0 / M_PI;

// Degrees: a reading on the horizon this far from 0 either way is an index error; farther, a typo (as the device)
static constexpr double STATE_FARTHEST_INDEX = 10;

static const char *provenance_name(const provenance_option provenance) {
    return provenance == PROVIDED ? "set" : provenance == CALCULATED ? "calculated" : "none";
}

static const char *headings_name(const heading_reference_t reference) {
    return reference == HEADING_COMPASS ? "compass" : reference == HEADING_MAGNETIC ? "magnetic" : "true";
}

// The settings saved after a change; false, with why, if they could not be: the change then lasts until the restart
static bool state_saved(const char **why) {
    if (!save_persistence()) {
        LOG_ERROR("ER2030", "Web: the settings could not be saved");
        *why = "Set, but NOT saved: it lasts until the device restarts";
        return false;
    }

    return true;
}

static bool in_range(const double value, const double lowest, const double highest) {
    return isfinite(value) && value >= lowest && value <= highest;
}


// ************** The changes

bool web_state_now(const char *date, const char *clock, const char **why) {
    timepoint_t time;

    if (!web_parse_time(date, clock, &time)) {
        *why = "Not a date and time";
        return false;
    }

    set_now(time);
    LOG_STATUS("Web: now set to %04u-%02u-%02u %02u:%02u:%02u", (unsigned) time.year, (unsigned) time.month,
               (unsigned) time.day, (unsigned) time.hour, (unsigned) time.minute, (unsigned) time.second);
    return state_saved(why);
}

// One value by name, typed as on the device: the course in the letter headings at the origin are shown in
bool web_state_set(const char *name, const double value, const char **why) {
    const bool course = strcmp(name, "course") == 0;
    const bool speed = strcmp(name, "speed") == 0;
    const bool distance = strcmp(name, "distance") == 0;
    const bool duration = strcmp(name, "duration") == 0;
    const bool eye = strcmp(name, "heightOfEye") == 0;
    const bool shape = strcmp(name, "shapeRatio") == 0;

    if (!course && !speed && !distance && !duration && !eye && !shape) {
        *why = "Not a value the device keeps";
        return false;
    }

    const double highest = course ? 360 : eye ? 20000 : shape ? 10 : INFINITY;
    const double lowest = shape ? 1 : 0;

    if (!in_range(value, lowest, highest)) {
        *why = course ? "A course from 0 to 360" : eye ? "A height of eye from 0 to 20000 m" :
               shape ? "A shape ratio from 1 to 10" : "Not a number of 0 or more";
        return false;
    }

    if (course) {
        Persistence.setCourse(heading_typed(value, web_place(ORIGIN_WAYPOINT)), PROVIDED);
    } else if (speed) {
        Persistence.setSpeed(value, PROVIDED);
    } else if (distance) {
        Persistence.setDistance(value, PROVIDED);
    } else if (duration) {
        Persistence.setDuration(value, PROVIDED);
    } else if (eye) {
        Persistence.setHeightOfEye(value);
    } else {
        Persistence.setShapeRatioThreshold(value);
    }

    LOG_STATUS("Web: %s set to %.3f", name, value);
    return state_saved(why);
}

// The sextant's reading on the horizon, degrees: the index error, the correction its opposite (Settings > Index error)
bool web_state_index(const double reading, const char **why) {
    const double error = reading > 180 ? reading - 360 : reading;

    if (!isfinite(reading) || reading < 0 || reading >= 360 || fabs(error) > STATE_FARTHEST_INDEX) {
        LOG_ERROR("ER2031", "Web: a reading of %.2f on the horizon is not near 0", reading);
        *why = "Not near 0: on the horizon a sextant reads near 0, or just under 360";
        return false;
    }

    Persistence.setIndexCorrection(-error / STATE_DEGREES);
    LOG_STATUS("Web: index correction set to %.1f' from a reading of %.4f", -error * 60, reading);
    return state_saved(why);
}

// A choice by name: the plan display, night, headings
bool web_state_choose(const char *name, const char *value, const char **why) {
    if (strcmp(name, "planView") == 0) {
        const bool list = strcmp(value, "list") == 0;

        if (!list && strcmp(value, "planisphere") != 0) {
            *why = "The plan display is list or planisphere";
            return false;
        }

        Persistence.setPlanView(list ? PLAN_VIEW_LIST : PLAN_VIEW_PLANISPHERE);
    } else if (strcmp(name, "night") == 0) {
        Persistence.setNight(strcmp(value, "1") == 0);
    } else if (strcmp(name, "headings") == 0) {
        const heading_reference_t reference = strcmp(value, "magnetic") == 0 ? HEADING_MAGNETIC :
                                              strcmp(value, "compass") == 0 ? HEADING_COMPASS : HEADING_TRUE;

        if (reference == HEADING_TRUE && strcmp(value, "true") != 0) {
            *why = "Headings are true, magnetic or compass";
            return false;
        }

        Persistence.setHeadingReference(reference);
    } else {
        *why = "Not a choice the device keeps";
        return false;
    }

    LOG_STATUS("Web: %s set to %s", name, value);
    return state_saved(why);
}

// The navigator's own variation, in the ranges the device's wizard takes; the annual change in degrees here
bool web_state_variation(const own_variation_t &given, const char **why) {
    if (!in_range(given.variation, -180, 180) || !in_range(given.year, 1900, 2100) ||
        !in_range(given.annualChange * 60, -60, 60) || !in_range(given.latitude, -90, 90) ||
        !in_range(given.longitude, -180, 180) || !in_range(given.radius, 0.1, 1000)) {
        *why = "A variation from -180 to 180, a year from 1900 to 2100, a change from -60' to 60' a year, a place, "
               "and a radius from 0.1 to 1000 nm";
        return false;
    }

    own_variation_t own = given;
    own.set = true;
    Persistence.setOwnVariation(own);
    LOG_STATUS("Web: own variation %.2f in %.0f, %.4f a year, at %.4f %.4f within %.1f nm", own.variation, own.year,
               own.annualChange, own.latitude, own.longitude, own.radius);
    return state_saved(why);
}

bool web_state_clear(const char *name, const char **why) {
    if (strcmp(name, "course") == 0) {
        Persistence.clearCourse();
    } else if (strcmp(name, "speed") == 0) {
        Persistence.clearSpeed();
    } else if (strcmp(name, "distance") == 0) {
        Persistence.clearDistance();
    } else if (strcmp(name, "duration") == 0) {
        Persistence.clearDuration();
    } else if (strcmp(name, "odometer") == 0) {
        Persistence.setOdometer(0);
    } else if (strcmp(name, "variation") == 0) {
        Persistence.clearOwnVariation();
    } else {
        *why = "Not a value the device clears";
        return false;
    }

    LOG_STATUS("Web: %s cleared", name);
    return state_saved(why);
}


// ************** The answer

static void reply_scalar(const char *name, const scalar_p &scalar, const double shown) {
    char line[96];
    snprintf(line, sizeof(line), "\"%s\":{\"provenance\":\"%s\",\"value\":%.4f},", name,
             provenance_name(scalar.provenance), scalar.provenance != NOT_SET ? shown : 0.0);
    web_reply(line);
}

static void send_state_values() {
    const timepoint_t now = get_now();
    const position_p origin = web_place(ORIGIN_WAYPOINT);
    const scalar_p course = Persistence.getCourse();
    const own_variation_t own = Persistence.getOwnVariation();
    const char letter = heading_letter(origin);
    char courseText[24] = "";
    char variation[32];
    char line[400];

    if (course.provenance != NOT_SET) {
        format_heading(courseText, sizeof(courseText), course.value, origin);
    }

    format_variation(variation, sizeof(variation), origin);
    web_reply_begin("application/json");
    snprintf(line, sizeof(line),
             "{\"now\":{\"set\":%s,\"date\":\"%04u-%02u-%02u\",\"time\":\"%02u:%02u:%02u\"},"
             "\"origin\":{\"set\":%s,\"latitude\":%.5f,\"longitude\":%.5f},"
             "\"course\":{\"provenance\":\"%s\",\"value\":%.4f,\"letter\":\"%s\",\"text\":\"%s\"},",
             now.year > 0 ? "true" : "false", (unsigned) now.year, (unsigned) now.month, (unsigned) now.day,
             (unsigned) now.hour, (unsigned) now.minute, (unsigned) now.second,
             origin.provenance != NOT_SET ? "true" : "false", origin.position.latitude, origin.position.longitude,
             provenance_name(course.provenance),
             course.provenance != NOT_SET ? heading_shown(course.value, origin) : 0.0,
             letter == 0 ? "" : (letter == 'M' ? "M" : letter == 'C' ? "C" : "T"), courseText);
    web_reply(line);
    reply_scalar("speed", Persistence.getSpeed(), Persistence.getSpeed().value);
    reply_scalar("distance", Persistence.getDistance(), Persistence.getDistance().value);
    reply_scalar("duration", Persistence.getDuration(), Persistence.getDuration().value);
    snprintf(line, sizeof(line),
             "\"odometer\":%.3f,\"heightOfEye\":%.2f,\"indexCorrection\":%.2f,\"shapeRatio\":%.3f,"
             "\"planView\":\"%s\",\"night\":%s,\"headings\":\"%s\",",
             Persistence.getOdometer(), Persistence.getHeightOfEye(),
             Persistence.getIndexCorrection() * STATE_DEGREES * 60, Persistence.getShapeRatioThreshold(),
             Persistence.getPlanView() == PLAN_VIEW_PLANISPHERE ? "planisphere" : "list",
             Persistence.getNight() ? "true" : "false", headings_name(heading_reference()));
    web_reply(line);
    snprintf(line, sizeof(line),
             "\"variation\":{\"atOrigin\":\"%s\",\"own\":{\"set\":%s,\"variation\":%.3f,\"year\":%.0f,"
             "\"change\":%.2f,\"latitude\":%.5f,\"longitude\":%.5f,\"radius\":%.1f}}}",
             origin.provenance != NOT_SET ? variation : "", own.set ? "true" : "false", own.variation, own.year,
             own.annualChange * 60, own.latitude, own.longitude, own.radius);
    web_reply(line);
    web_reply_end();
}

static double argument_number(const char *name, bool *given) {
    char text[24] = {};
    const bool found = web_argument(name, text, sizeof(text));
    char *end = nullptr;
    const double value = strtod(text, &end);
    *given = *given && found && end != text && *end == '\0';
    return value;
}

static bool post_variation(const char **why) {
    bool given = true;
    own_variation_t own;
    own.variation = argument_number("variation", &given);
    own.year = argument_number("year", &given);
    own.annualChange = argument_number("change", &given) / 60;
    own.latitude = argument_number("latitude", &given);
    own.longitude = argument_number("longitude", &given);
    own.radius = argument_number("radius", &given);

    if (!given) {
        *why = "variation=, year=, change=, latitude=, longitude= and radius=, numbers";
        return false;
    }

    return web_state_variation(own, why);
}

// /api/state: GET every value; POST a change, answered with every value as it then is, or why it could not be made
static void send_state() {
    if (!web_posted()) {
        send_state_values();
        return;
    }

    char set[16] = {};
    char clear[16] = {};
    char text[24] = {};
    web_argument("set", set, sizeof(set));
    web_argument("clear", clear, sizeof(clear));
    web_argument("value", text, sizeof(text));
    const char *why = "set= or clear=";
    bool done = false;

    if (clear[0] != '\0') {
        done = web_state_clear(clear, &why);
    } else if (strcmp(set, "now") == 0) {
        char date[16] = {};
        char clock[16] = {};
        web_argument("date", date, sizeof(date));
        web_argument("time", clock, sizeof(clock));
        done = web_state_now(date, clock, &why);
    } else if (strcmp(set, "index") == 0) {
        bool given = true;
        const double reading = argument_number("reading", &given);
        why = "reading=, degrees";
        done = given && web_state_index(reading, &why);
    } else if (strcmp(set, "variation") == 0) {
        done = post_variation(&why);
    } else if (strcmp(set, "planView") == 0 || strcmp(set, "night") == 0 || strcmp(set, "headings") == 0) {
        done = web_state_choose(set, text, &why);
    } else if (set[0] != '\0') {
        bool given = true;
        const double value = argument_number("value", &given);
        why = "value=, a number";
        done = given && web_state_set(set, value, &why);
    }

    if (!done) {
        web_reply_error(409, why);
        return;
    }

    send_state_values();
}

void web_state_routes() {
    web_route("/api/state", send_state);
}


// ************** The self test

static cJSON *captured_state(char *buffer, const size_t size) {
    web_capture(buffer, size);
    send_state_values();
    const bool fitted = web_capture_end();
    return fitted ? cJSON_Parse(buffer) : nullptr;
}

static double state_number(const cJSON *state, const char *name, const char *inner = nullptr) {
    const cJSON *item = cJSON_GetObjectItem(state, name);
    item = inner != nullptr ? cJSON_GetObjectItem(item, inner) : item;
    return cJSON_IsNumber(item) ? item->valuedouble : NAN;
}

static const char *state_text(const cJSON *state, const char *name, const char *inner = nullptr) {
    const cJSON *item = cJSON_GetObjectItem(state, name);
    item = inner != nullptr ? cJSON_GetObjectItem(item, inner) : item;
    return cJSON_IsString(item) ? item->valuestring : "";
}

/*
 * The values set as the page sets them, each read back by /api/state, the ranges refused, and every value put back as
 * it was
 */
void test_web_state(self_test_t *test) {
    static char buffer[2048];
    const char *why = "";
    const double eye = Persistence.getHeightOfEye();
    const double index = Persistence.getIndexCorrection();
    const scalar_p speed = Persistence.getSpeed();
    const heading_reference_t headings = Persistence.getHeadingReference();
    const own_variation_t own = Persistence.getOwnVariation();
    const timepoint_t now = get_now();

    check_true(test, "state: height of eye set", web_state_set("heightOfEye", 3.5, &why));
    check_true(test, "state: speed set", web_state_set("speed", 6.2, &why));
    check_true(test, "state: index error from 359 58.5' on the horizon", web_state_index(359.975, &why));
    check_true(test, "state: headings magnetic", web_state_choose("headings", "magnetic", &why));
    check_true(test, "state: now set", web_state_now("2026-12-28", "06:15:30", &why));
    cJSON *state = captured_state(buffer, sizeof(buffer));
    check_true(test, "state: /api/state read", state != nullptr);
    check_near(test, "state: height of eye read back", state_number(state, "heightOfEye"), 3.5, 1e-6, "m");
    check_near(test, "state: speed read back", state_number(state, "speed", "value"), 6.2, 1e-6, "kn");
    check_text(test, "state: speed set by the navigator", state_text(state, "speed", "provenance"), "set");
    check_near(test, "state: index correction 1.5' added", state_number(state, "indexCorrection"), 1.5, 0.01, "'");
    check_text(test, "state: headings read back", state_text(state, "headings"), "magnetic");
    check_text(test, "state: now read back", state_text(state, "now", "time"), "06:15:30");
    cJSON_Delete(state);

    check_true(test, "state: a height of eye out of range refused", !web_state_set("heightOfEye", -1, &why));
    check_true(test, "state: a course past 360 refused", !web_state_set("course", 361, &why));
    check_true(test, "state: a reading far from 0 refused", !web_state_index(12, &why));
    check_true(test, "state: an unknown value refused", !web_state_set("tide", 1, &why));
    check_true(test, "state: headings of another kind refused", !web_state_choose("headings", "grid", &why));
    check_true(test, "state: speed cleared", web_state_clear("speed", &why) &&
                                             Persistence.getSpeed().provenance == NOT_SET);

    own_variation_t wrong;
    wrong.year = 2026;
    wrong.radius = 0;
    check_true(test, "state: an own variation of no radius refused", !web_state_variation(wrong, &why));

    // As they were
    Persistence.setHeightOfEye(eye);
    Persistence.setIndexCorrection(index);
    if (speed.provenance != NOT_SET) {
        Persistence.setSpeed(speed.value, speed.provenance);
    }
    Persistence.setHeadingReference(headings);
    Persistence.setOwnVariation(own);
    set_now(now);
    check_true(test, "state: the settings put back as they were", save_persistence());
}
