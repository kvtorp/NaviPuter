//
// The passage's calculations and the device's vitals from the web view (the user, 2026-12-28; info/web-view.md): the
// four of Passage > Calculate, each as the device's own page makes it and keeps what it keeps, and what Device >
// Maintenance > Vitals shows, with the heap, the time since the start and the WiFi's signal
//
//     POST /api/calculate?do=distance         the rhumb line's course and distance, origin to destination; kept, and
//                                             the duration from the speed, or the speed from the duration
//                         ?do=destination     the destination from the origin, the course and the distance (or the
//                                             speed and the duration); kept as the destination, calculated
//                         ?do=offset&nm=&side=port|starboard
//                                             the course that passes the destination at a distance; kept, and the
//                                             destination cleared
//     GET  /api/calculate?do=greatcircle      the great circle, origin to destination, and its rhumb legs; nothing kept
//     GET  /api/vitals
//

#include "device_ui.h"
#include <web_server.h>
#include <places.h>
#include <waypoint_library.h>
#include <navigation.h>
#include <calculations.h>
#include <geodesy.h>
#include <headings.h>
#include <persistence.h>
#include <logging.h>
#include <self_test.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <memory>

// What is missing, the first of them, as the device's page says it
static const char *missing_text(const bool originMissing, const bool destinationMissing) {
    return originMissing ? "No origin set" : destinationMissing ? "No destination set" : "";
}

bool web_calculate_distance(Places &where, course_distance_t *result, const char **why) {
    *result = calculate_course_distance(where.origin(), where.destination());

    if (!result->calculated) {
        *why = missing_text(result->originMissing, result->destinationMissing);
        return false;
    }

    LOG_STATUS("Web: course %.1f and distance %.1f nm, origin to destination", result->course, result->distance);
    return true;
}

bool web_calculate_destination(Places &where, destination_t *result, const char **why) {
    *result = calculate_destination(where.origin());

    if (!result->calculated) {
        *why = result->originMissing ? "No origin set" : result->courseMissing ? "No course set"
             : result->distanceMissing ? "No distance set, and no speed and duration" : "The course reaches a pole";
        return false;
    }

    if (!where.setDestination(result->destination, CALCULATED)) {
        LOG_ERROR("ER2045", "Web: the destination calculated could not be kept");
        *why = "Calculated, and not kept";
        return false;
    }

    LOG_STATUS("Web: destination calculated, %.5f %.5f", result->destination.latitude, result->destination.longitude);
    return true;
}

// side: 1 passes by starboard, -1 by port
bool web_calculate_offset(Places &where, const double nm, const int side, course_offset_result_t *result,
                          const char **why) {
    if (!isfinite(nm) || nm <= 0 || (side != 1 && side != -1)) {
        *why = "A distance above 0 nm, and the side, port or starboard";
        return false;
    }

    course_offset_t offset;
    offset.distance.value = nm;
    offset.distance.provenance = PROVIDED;
    offset.direction.value = side;
    offset.direction.provenance = PROVIDED;
    *result = calculate_course_offset(offset, where.origin(), where.destination());

    if (!result->toDestination.calculated) {
        *why = missing_text(result->toDestination.originMissing, result->toDestination.destinationMissing);
        return false;
    }

    if (result->destinationPassed && !where.clearDestination()) {
        LOG_ERROR("ER2046", "Web: the destination passed by could not be cleared");
        *why = "The course is kept, and the destination could not be cleared";
        return false;
    }

    LOG_STATUS("Web: course offset %.1f nm to %s: %s", nm, side > 0 ? "starboard" : "port",
               result->within ? "already within, no course" : "a new course, the destination cleared");
    return true;
}

static void reply_heading(const char *name, const double degrees, const position_p &from, const bool last) {
    char text[24];
    char line[96];
    format_heading(text, sizeof(text), degrees, from);
    snprintf(line, sizeof(line), "\"%s\":%.4f,\"%sText\":\"%s\"%s", name, degrees, name, text, last ? "" : ",");
    web_reply(line);
}

static bool argument_double(const char *name, double *value) {
    char text[24] = {};
    const bool found = web_argument(name, text, sizeof(text));
    char *end = nullptr;
    *value = strtod(text, &end);
    return found && end != text && *end == '\0';
}

static void send_distance() {
    course_distance_t result;
    const char *why = "";

    if (!web_calculate_distance(places, &result, &why)) {
        web_reply_error(409, why);
        return;
    }

    // The duration from the speed, or the speed from the duration, where one was set; null otherwise
    char duration[24] = "null";
    char speed[24] = "null";

    if (result.durationCalculated) {
        snprintf(duration, sizeof(duration), "%.4f", result.duration);
    }

    if (result.speedCalculated) {
        snprintf(speed, sizeof(speed), "%.3f", result.speed);
    }

    char line[160];
    web_reply_begin("application/json");
    web_reply("{");
    reply_heading("course", result.course, places.origin(), false);
    snprintf(line, sizeof(line), "\"distance\":%.3f,\"duration\":%s,\"speed\":%s,\"saved\":%s}", result.distance,
             duration, speed, result.saved ? "true" : "false");
    web_reply(line);
    web_reply_end();
}

static void send_destination() {
    destination_t result;
    const char *why = "";

    if (!web_calculate_destination(places, &result, &why)) {
        web_reply_error(409, why);
        return;
    }

    char line[120];
    snprintf(line, sizeof(line), "{\"latitude\":%.6f,\"longitude\":%.6f,\"saved\":%s}", result.destination.latitude,
             result.destination.longitude, result.saved ? "true" : "false");
    web_reply_begin("application/json");
    web_reply(line);
    web_reply_end();
}

static void send_offset() {
    double nm = NAN;
    char side[16] = {};
    web_argument("side", side, sizeof(side));
    const int direction = strcmp(side, "starboard") == 0 ? 1 : strcmp(side, "port") == 0 ? -1 : 0;
    course_offset_result_t result;
    const char *why = "nm= and side=port or starboard";
    // The base course from the origin, before a new course is kept
    const position_p origin = places.origin();

    if (!argument_double("nm", &nm) || !web_calculate_offset(places, nm, direction, &result, &why)) {
        web_reply_error(409, why);
        return;
    }

    char line[120];
    web_reply_begin("application/json");
    snprintf(line, sizeof(line), "{\"within\":%s,\"distance\":%.3f,\"offset\":%.3f,", result.within ? "true" : "false",
             result.toDestination.distance, result.offset);
    web_reply(line);
    reply_heading("base", result.toDestination.course, origin, false);
    reply_heading("course", result.course, origin, true);
    web_reply(result.saved ? ",\"saved\":true}" : ",\"saved\":false}");
    web_reply_end();
}

// The great circle, its vertex, and the points cutting it into rhumb legs of at most GREAT_CIRCLE_LEG_NM
static void send_great_circle() {
    const position_p origin = places.origin();
    const position_p destination = places.destination();

    if (origin.provenance == NOT_SET || destination.provenance == NOT_SET) {
        web_reply_error(409, missing_text(origin.provenance == NOT_SET, destination.provenance == NOT_SET));
        return;
    }

    const position_coords &from = origin.position;
    const position_coords &to = destination.position;
    const geodesic_t geodesic = geodesic_inverse(from, to);
    double rhumbCourse = 0;
    double rhumbDistance = 0;
    loxodrome_course_distance(from, to, &rhumbCourse, &rhumbDistance);
    uint32_t legs = (uint32_t) ceil(geodesic.distance / GREAT_CIRCLE_LEG_NM);
    legs = legs < 1 ? 1 : legs > GREAT_CIRCLE_MAX_LEGS ? GREAT_CIRCLE_MAX_LEGS : legs;
    std::unique_ptr<position_coords[]> points(new (std::nothrow) position_coords[legs + 1]);

    if (!points) {
        LOG_ERROR("ER2047", "Web: no memory for the great circle's points");
        web_reply_error(503, "No memory for the points");
        return;
    }

    geodesic_division(from, to, legs, points.get());
    char line[200];
    web_reply_begin("application/json");
    snprintf(line, sizeof(line), "{\"distance\":%.3f,\"rhumbDistance\":%.3f,", geodesic.distance, rhumbDistance);
    web_reply(line);
    reply_heading("initial", geodesic.initialCourse, origin, false);
    reply_heading("final", geodesic.finalCourse, destination, false);
    reply_heading("rhumb", rhumbCourse, origin, false);
    snprintf(line, sizeof(line), "\"vertex\":{\"known\":%s,\"onLeg\":%s,\"distance\":%.3f,\"latitude\":%.6f,"
             "\"longitude\":%.6f},\"points\":[", geodesic.vertexKnown ? "true" : "false",
             geodesic.vertexOnLeg ? "true" : "false", geodesic.vertexDistance, geodesic.vertex.latitude,
             geodesic.vertex.longitude);
    web_reply(line);

    for (uint32_t n = 0; n <= legs; n++) {
        double course = 0;
        double distance = 0;
        char text[24] = "";

        if (n < legs) {
            loxodrome_course_distance(points[n], points[n + 1], &course, &distance);
            format_heading(text, sizeof(text), course, points[n]);
        }

        snprintf(line, sizeof(line), "%s{\"latitude\":%.6f,\"longitude\":%.6f,\"course\":%.4f,\"courseText\":\"%s\","
                 "\"distance\":%.3f}", n == 0 ? "" : ",", points[n].latitude, points[n].longitude, course, text,
                 distance);
        web_reply(line);
    }

    web_reply("]}");
    web_reply_end();
}

// /api/calculate: do= distance, destination or offset, posted; greatcircle read
static void send_calculate() {
    char what[16] = {};
    web_argument("do", what, sizeof(what));
    const bool posted = web_posted();

    if (strcmp(what, "greatcircle") == 0) {
        send_great_circle();
    } else if (posted && strcmp(what, "distance") == 0) {
        send_distance();
    } else if (posted && strcmp(what, "destination") == 0) {
        send_destination();
    } else if (posted && strcmp(what, "offset") == 0) {
        send_offset();
    } else {
        web_reply_error(400, "do= is greatcircle, or posted, distance, destination or offset");
    }
}

static void send_vitals() {
    vitals_t vitals;
    read_vitals(&vitals);
    char line[400];
    snprintf(line, sizeof(line), "{\"batteryMillivolts\":%d,\"batteryLevel\":%ld,\"flashFree\":%lu,\"flashTotal\":%lu,"
             "\"card\":%s,\"cardFree\":%llu,\"cardTotal\":%llu,\"flashYears\":\"%s\",\"cardYears\":\"%s\","
             "\"heapFree\":%lu,\"heapLargest\":%lu,\"uptime\":%lu,\"signal\":%d}", (int) vitals.batteryMillivolts,
             (long) vitals.batteryLevel, (unsigned long) vitals.flashFree, (unsigned long) vitals.flashTotal,
             vitals.card ? "true" : "false", (unsigned long long) vitals.cardFree,
             (unsigned long long) vitals.cardTotal, vitals.flashYears, vitals.cardYears,
             (unsigned long) heap_caps_get_free_size(MALLOC_CAP_8BIT),
             (unsigned long) heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), millis() / 1000UL,
             (int) WiFi.RSSI());
    web_reply_begin("application/json");
    web_reply(line);
    web_reply_end();
}

void web_calculate_routes() {
    web_route("/api/calculate", send_calculate);
    web_route("/api/vitals", send_vitals);
}


// ************** The self test

/*
 * On the self test's own files: Palma to Barcelona by the rhumb line, then the destination found again from the
 * course and distance kept; the course offset passing it; the passage's values put back as they were
 */
void test_web_calculate(self_test_t *test) {
    const bool folderMade = use_self_test_files(true);

    if (!check_true(test, "web calculate: the self test's folders", folderMade)) {
        use_self_test_files(false);
        return;
    }

    std::unique_ptr<WaypointLibrary> library(new (std::nothrow) WaypointLibrary());
    std::unique_ptr<Places> where(library != nullptr ? new (std::nothrow) Places(*library) : nullptr);

    if (!check_true(test, "web calculate: memory for the test's library and places", where != nullptr)) {
        use_self_test_files(false);
        return;
    }

    library->initialise();
    const scalar_p course = Persistence.getCourse();
    const scalar_p speed = Persistence.getSpeed();
    const scalar_p distance = Persistence.getDistance();
    const scalar_p duration = Persistence.getDuration();
    Persistence.clearSpeed();
    Persistence.clearDuration();

    const char *why = "";
    const position_coords palma = position_at_lat_lon(39.55, 2.63);
    const position_coords barcelona = position_at_lat_lon(41.35, 2.17);
    course_distance_t toBarcelona;
    destination_t found;
    course_offset_result_t offset;

    where->clearOrigin();
    check_true(test, "web calculate: no origin, refused", !web_calculate_distance(*where, &toBarcelona, &why) &&
                                                         strcmp(why, "No origin set") == 0);
    where->setOrigin(palma, PROVIDED);
    where->setDestination(barcelona, PROVIDED);
    const bool calculated = web_calculate_distance(*where, &toBarcelona, &why);
    double expectedCourse = 0;
    double expectedDistance = 0;
    loxodrome_course_distance(palma, barcelona, &expectedCourse, &expectedDistance);
    check_true(test, "web calculate: the rhumb line, Palma to Barcelona", calculated);
    check_near(test, "web calculate: the distance, as the loxodrome gives it", toBarcelona.distance, expectedDistance,
               1e-6, " nm");
    check_near(test, "web calculate: the course kept", Persistence.getCourse().value, toBarcelona.course, 1e-6, "°");

    where->clearDestination();
    const bool destined = web_calculate_destination(*where, &found, &why);
    check_true(test, "web calculate: the destination from the course and distance kept, calculated",
               destined && where->destination().provenance == CALCULATED);
    check_near(test, "web calculate: Barcelona found again, latitude",
               where->destination().position.latitude, 41.35, 1e-6, "°");
    check_near(test, "web calculate: Barcelona found again, longitude",
               where->destination().position.longitude, 2.17, 1e-6, "°");

    check_true(test, "web calculate: an offset of no distance refused",
               !web_calculate_offset(*where, 0, 1, &offset, &why));
    const bool offsetMade = web_calculate_offset(*where, 5, 1, &offset, &why);
    check_true(test, "web calculate: the course offset to starboard, the destination cleared",
               offsetMade && !offset.within && where->destination().provenance == NOT_SET);
    check_near(test, "web calculate: the offset, asin(5 / distance)", offset.offset,
               asin(5 / toBarcelona.distance) * 180 / M_PI, 1e-6, "°");

    // As they were
    where->clearOrigin();
    course.provenance != NOT_SET ? Persistence.setCourse(course.value, course.provenance) : Persistence.clearCourse();
    speed.provenance != NOT_SET ? Persistence.setSpeed(speed.value, speed.provenance) : Persistence.clearSpeed();
    distance.provenance != NOT_SET ? Persistence.setDistance(distance.value, distance.provenance)
                                   : Persistence.clearDistance();
    duration.provenance != NOT_SET ? Persistence.setDuration(duration.value, duration.provenance)
                                   : Persistence.clearDuration();
    check_true(test, "web calculate: the passage put back as it was", save_persistence());
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));
    use_self_test_files(false);
}
