//
// The routes from the web view (todo 4.6; the user, 2026-12-28; info/web-view.md, info/routes.md): each with its points
// and legs, both ways, great circle and rhumb line; made, deleted, a point put in, a waypoint, a typed position or a copy
// of the origin or destination, a point taken out, a leg split along its great circle, followed from a point, the next
// leg travelled, no longer followed. Each by the device's own RouteBook
//
//     GET  /api/routes             every route, its points and legs
//     POST /api/routes?do=new&name=, do=delete&route=
//                     ?do=add&route=&after=[&number= | &lat=&lon= | &place=origin|destination]  after= a point's slot,
//                                                                                                none for the first
//                     ?do=remove&point=, do=split&point=[&longest=], do=follow&route=&point=, do=next, do=stop
//

#include "device_ui.h"
#include <web_server.h>
#include <route_book.h>
#include <waypoint_library.h>
#include <places.h>
#include <geodesy.h>
#include <logging.h>
#include <self_test.h>
#include <cJSON.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <memory>

static void routes_plain(char *out, const size_t size, const char *text) {
    size_t at = 0;

    for (const char *c = text; *c != '\0' && at + 1 < size; c++) {
        out[at++] = *c == '"' || *c == '\\' || (uint8_t) *c < 0x20 ? '?' : *c;
    }

    out[at] = '\0';
}

// A point of the route in routeSlot, or ROUTE_NONE for before the first
static bool point_of(RouteBook &book, const uint32_t routeSlot, const uint32_t pointSlot) {
    route_point_t point;
    return pointSlot == ROUTE_NONE || (book.point(pointSlot, &point) && point.route == routeSlot);
}


// ************** The changes

bool web_route_new(RouteBook &book, const char *name, route_t *made, const char **why) {
    file_string given = {};
    strncpy(given.buffer, name, FILE_STRING_LENGTH);

    if (given.buffer[0] == '\0') {
        *why = "A name";
        return false;
    }

    if (!book.newRoute(given, made)) {
        LOG_ERROR("ER2040", "Web: the route %s could not be made", given.buffer);
        *why = "Could not be made";
        return false;
    }

    LOG_STATUS("Web: route R%lu %s made", (unsigned long) made->number, made->name.buffer);
    return true;
}

bool web_route_delete(RouteBook &book, const uint32_t routeSlot, const char **why) {
    route_t route;

    if (!book.route(routeSlot, &route)) {
        *why = "No such route";
        return false;
    }

    if (!book.removeRoute(routeSlot)) {
        LOG_ERROR("ER2041", "Web: the route R%lu could not be deleted", (unsigned long) route.number);
        *why = "Could not be deleted";
        return false;
    }

    LOG_STATUS("Web: route R%lu %s deleted", (unsigned long) route.number, route.name.buffer);
    return true;
}


// A point into a route after a point of it, or first with ROUTE_NONE: a waypoint by its number, a position typed, or a
// copy of the origin or destination, as the device's route page puts them in
bool web_route_add(RouteBook &book, const uint32_t routeSlot, const uint32_t after, const web_point_kind_t kind,
                   const uint32_t number, const double latitude, const double longitude, const char **why) {
    route_t route;
    route_point_t point;

    if (!book.route(routeSlot, &route) || !point_of(book, routeSlot, after)) {
        *why = "No such route or point";
        return false;
    }

    if (kind == WEB_POINT_POSITION && !(isfinite(latitude) && isfinite(longitude) && fabs(latitude) <= 90 &&
                                        fabs(longitude) <= 180)) {
        *why = "A latitude from -90 to 90 and a longitude from -180 to 180";
        return false;
    }

    const bool added = kind == WEB_POINT_WAYPOINT ? book.addWaypoint(routeSlot, after, number, &point) :
                       kind == WEB_POINT_POSITION ?
                       book.addPosition(routeSlot, after, position_at_lat_lon(latitude, longitude), WAYPOINT_TYPED,
                                        &point) :
                       book.addPlace(routeSlot, after, kind == WEB_POINT_ORIGIN, &point);

    if (!added) {
        LOG_ERROR("ER2042", "Web: a point could not be put into R%lu", (unsigned long) route.number);
        *why = kind == WEB_POINT_WAYPOINT ? "No such waypoint" : kind == WEB_POINT_POSITION ? "Could not be put in" :
               "That place is not set";
        return false;
    }

    LOG_STATUS("Web: a point put into R%lu %s", (unsigned long) route.number, route.name.buffer);
    return true;
}

bool web_route_remove(RouteBook &book, const uint32_t pointSlot, const char **why) {
    route_point_t point;

    if (!book.point(pointSlot, &point)) {
        *why = "No such point";
        return false;
    }

    if (!book.removePoint(pointSlot)) {
        LOG_ERROR("ER2043", "Web: the point in slot %lu could not be taken out", (unsigned long) pointSlot);
        *why = "Could not be taken out";
        return false;
    }

    LOG_STATUS("Web: a point taken out of its route");
    return true;
}

bool web_route_split(RouteBook &book, const uint32_t pointSlot, const double longest, uint32_t *parts,
                     const char **why) {
    if (!isfinite(longest) || longest < GREAT_CIRCLE_SHORTEST_PART_NM) {
        *why = "Parts of 10 nm or more";
        return false;
    }

    if (!book.splitLeg(pointSlot, longest, parts)) {
        *why = "No leg after that point";
        return false;
    }

    LOG_STATUS("Web: a leg split into %lu parts of at most %.0f nm", (unsigned long) *parts, longest);
    return true;
}

bool web_route_follow(RouteBook &book, const uint32_t routeSlot, const uint32_t pointSlot, const char **why) {
    if (!point_of(book, routeSlot, pointSlot) || pointSlot == ROUTE_NONE) {
        *why = "No such route or point";
        return false;
    }

    const route_leg_t leg = book.follow(routeSlot, pointSlot);

    if (!leg.started || !leg.saved) {
        *why = leg.waypointMissing ? "A point's waypoint is missing" : !leg.started ? "No point after that one" :
               "Could not be saved";
        return false;
    }

    LOG_STATUS("Web: route followed, %s to %s", leg.from.name.buffer, leg.to.name.buffer);
    return true;
}

bool web_route_next(RouteBook &book, const char **why) {
    route_t active;

    if (!book.activeRoute(&active)) {
        *why = "No route is followed";
        return false;
    }

    const route_leg_t leg = book.nextLeg();

    if (!leg.started && !leg.finished) {
        *why = leg.waypointMissing ? "A point's waypoint is missing" : "Could not go on";
        return false;
    }

    LOG_STATUS("Web: the leg travelled%s", leg.finished ? ", the route finished" : "");
    return true;
}

bool web_route_stop(RouteBook &book, const char **why) {
    if (!book.stopFollowing()) {
        *why = "Could not be saved";
        return false;
    }

    LOG_STATUS("Web: no route followed");
    return true;
}


// ************** The answer

// One point of a route as the page has it, with the leg from it to the next, or none after the last
static void reply_point(const route_point_t &point, const waypoint_t &waypoint, const bool found, const bool comma,
                        const waypoint_t *next) {
    char pointName[FILE_STRING_LENGTH + 1];
    char description[WAYPOINTS_DESCRIPTION_LENGTH + 1];
    char legText[200] = "null";
    char line[400];
    routes_plain(pointName, sizeof(pointName), found ? waypoint.name.buffer : "");
    routes_plain(description, sizeof(description), found ? waypoint.description.buffer : "");

    // Both ways, as RouteBook::legWays has them, from the positions already read
    if (found && next != nullptr) {
        const geodesic_t greatCircle = geodesic_inverse(waypoint.position, next->position);
        double rhumbCourse = 0;
        double rhumbDistance = 0;
        loxodrome_course_distance(waypoint.position, next->position, &rhumbCourse, &rhumbDistance);
        snprintf(legText, sizeof(legText), "{\"rhumbCourse\":%.2f,\"rhumbDistance\":%.2f,\"initialCourse\":%.2f,"
                 "\"finalCourse\":%.2f,\"greatCircle\":%.2f}", rhumbCourse, rhumbDistance, greatCircle.initialCourse,
                 greatCircle.finalCourse, greatCircle.distance);
    }

    snprintf(line, sizeof(line), "%s{\"slot\":%lu,\"number\":%lu,\"found\":%s,\"name\":\"%s\",\"description\":"
             "\"%s\",\"routeOnly\":%s,\"latitude\":%.6f,\"longitude\":%.6f,\"leg\":%s}", comma ? "," : "",
             (unsigned long) point.slot, (unsigned long) point.waypoint, found ? "true" : "false", pointName,
             description, found && waypoint.routeOnly ? "true" : "false", found ? waypoint.position.latitude : 0.0,
             found ? waypoint.position.longitude : 0.0, legText);
    web_reply(line);
}

/*
 * A route and its points, each point's waypoint read once: a point is answered when the next is read, its leg then
 * known, as each read opens the files, some 50 ms on the card
 */
static void reply_route(RouteBook &book, const route_t &route, const bool first) {
    char name[FILE_STRING_LENGTH + 1];
    char line[200];
    routes_plain(name, sizeof(name), route.name.buffer);
    snprintf(line, sizeof(line), "%s{\"slot\":%lu,\"number\":%lu,\"name\":\"%s\",\"count\":%lu,\"active\":%s,"
             "\"heading\":%ld,\"points\":[", first ? "" : ",", (unsigned long) route.slot,
             (unsigned long) route.number, name, (unsigned long) route.count, route.active ? "true" : "false",
             route.heading == ROUTE_NONE ? -1L : (long) route.heading);
    web_reply(line);
    route_point_t point;
    route_point_t previous;
    waypoint_t previousWaypoint;
    bool previousFound = false;
    uint32_t read = 0;

    for (uint32_t at = route.first; at != ROUTE_NONE && read < route.count && book.point(at, &point);
         at = point.next) {
        waypoint_t waypoint;
        const bool found = book.pointWaypoint(point, &waypoint);

        if (read > 0) {
            reply_point(previous, previousWaypoint, previousFound, read > 1, found ? &waypoint : nullptr);
        }

        previous = point;
        previousWaypoint = waypoint;
        previousFound = found;
        read++;
    }

    if (read > 0) {
        reply_point(previous, previousWaypoint, previousFound, read > 1, nullptr);
    }

    web_reply("]}");
}

static void send_routes_state() {
    web_reply_begin("application/json");
    web_reply("[");
    route_t route;
    bool first = true;

    for (uint32_t slot = 0; routeBook.findRoute(slot, &route); slot = route.slot + 1) {
        reply_route(routeBook, route, first);
        first = false;
    }

    web_reply("]");
    web_reply_end();
}

static bool route_argument(const char *name, uint32_t *value) {
    char text[16] = {};
    const bool found = web_argument(name, text, sizeof(text));

    if (found && strcmp(text, "none") == 0) {
        *value = ROUTE_NONE;
        return true;
    }

    char *end = nullptr;
    *value = (uint32_t) strtoul(text, &end, 10);
    return found && end != text && *end == '\0';
}

static bool route_double(const char *name, double *value) {
    char text[24] = {};
    const bool found = web_argument(name, text, sizeof(text));
    char *end = nullptr;
    *value = strtod(text, &end);
    return found && end != text && *end == '\0';
}

static bool post_add(const char **why) {
    uint32_t routeSlot = 0;
    uint32_t after = ROUTE_NONE;
    uint32_t number = 0;
    double latitude = NAN;
    double longitude = NAN;
    char place[16] = {};

    if (!route_argument("route", &routeSlot) || !route_argument("after", &after)) {
        *why = "route= and after=";
        return false;
    }

    if (route_argument("number", &number)) {
        return web_route_add(routeBook, routeSlot, after, WEB_POINT_WAYPOINT, number, NAN, NAN, why);
    }

    if (route_double("lat", &latitude) && route_double("lon", &longitude)) {
        return web_route_add(routeBook, routeSlot, after, WEB_POINT_POSITION, 0, latitude, longitude, why);
    }

    web_argument("place", place, sizeof(place));
    const bool origin = strcmp(place, "origin") == 0;

    if (!origin && strcmp(place, "destination") != 0) {
        *why = "number=, lat= and lon=, or place=origin|destination";
        return false;
    }

    return web_route_add(routeBook, routeSlot, after, origin ? WEB_POINT_ORIGIN : WEB_POINT_DESTINATION, 0, NAN, NAN,
                         why);
}

// /api/routes: GET every route; POST a change, answered with every route as it then is
static void send_routes() {
    if (!web_posted()) {
        send_routes_state();
        return;
    }

    char what[8] = {};
    char name[FILE_STRING_LENGTH * 2] = {};
    web_argument("do", what, sizeof(what));
    web_argument("name", name, sizeof(name));
    const char *why = "do= is new, delete, add, remove, split, follow, next or stop";
    bool done = false;
    uint32_t routeSlot = 0;
    uint32_t pointSlot = 0;

    if (strcmp(what, "new") == 0) {
        route_t made;
        done = web_route_new(routeBook, name, &made, &why);
    } else if (strcmp(what, "delete") == 0) {
        why = "route=";
        done = route_argument("route", &routeSlot) && web_route_delete(routeBook, routeSlot, &why);
    } else if (strcmp(what, "add") == 0) {
        done = post_add(&why);
    } else if (strcmp(what, "remove") == 0) {
        why = "point=";
        done = route_argument("point", &pointSlot) && web_route_remove(routeBook, pointSlot, &why);
    } else if (strcmp(what, "split") == 0) {
        double longest = GREAT_CIRCLE_DEFAULT_PART_NM;
        uint32_t parts = 0;
        route_double("longest", &longest);
        why = "point=";
        done = route_argument("point", &pointSlot) && web_route_split(routeBook, pointSlot, longest, &parts, &why);
    } else if (strcmp(what, "follow") == 0) {
        why = "route= and point=";
        done = route_argument("route", &routeSlot) && route_argument("point", &pointSlot) &&
               web_route_follow(routeBook, routeSlot, pointSlot, &why);
    } else if (strcmp(what, "next") == 0) {
        done = web_route_next(routeBook, &why);
    } else if (strcmp(what, "stop") == 0) {
        done = web_route_stop(routeBook, &why);
    }

    if (!done) {
        web_reply_error(409, why);
        return;
    }

    send_routes_state();
}

void web_routes_routes() {
    web_route("/api/routes", send_routes);
}


// ************** The self test

/*
 * On the self test's own files: a route made, a waypoint, a typed position and the origin put in, the order kept, a
 * leg split, followed and travelled, a point taken out, the route deleted, with its own waypoints
 */
void test_web_routes(self_test_t *test) {
    const bool folderMade = use_self_test_files(true);

    if (!check_true(test, "web routes: the self test's folders", folderMade)) {
        use_self_test_files(false);
        return;
    }

    unlink_own_file(working_path(MAIN_ROUTES));
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));

    std::unique_ptr<WaypointLibrary> library(new (std::nothrow) WaypointLibrary());
    std::unique_ptr<Places> where(library != nullptr ? new (std::nothrow) Places(*library) : nullptr);
    std::unique_ptr<RouteBook> book(where != nullptr ? new (std::nothrow) RouteBook(*library, *where) : nullptr);

    if (!check_true(test, "web routes: memory for the test's library, places and route book", book != nullptr)) {
        use_self_test_files(false);
        return;
    }

    library->initialise();
    const char *why = "";
    waypoint_t palma;
    palma.name = {};
    strncpy(palma.name.buffer, "Palma", FILE_STRING_LENGTH);
    palma.position = position_at_lat_lon(39.55, 2.63);
    const bool added = library->add(&palma);
    where->setOrigin(position_at_lat_lon(41.38, 2.18), PROVIDED);

    route_t route;
    check_true(test, "web routes: a route made", added && web_route_new(*book, "Baleares", &route, &why));
    check_true(test, "web routes: a route needs a name", !web_route_new(*book, "", &route, &why));
    check_true(test, "web routes: the waypoint put in first",
               web_route_add(*book, route.slot, ROUTE_NONE, WEB_POINT_WAYPOINT, palma.number, NAN, NAN, &why));
    check_true(test, "web routes: the origin put in first, before it",
               web_route_add(*book, route.slot, ROUTE_NONE, WEB_POINT_ORIGIN, 0, NAN, NAN, &why));
    check_true(test, "web routes: no such waypoint refused",
               !web_route_add(*book, route.slot, ROUTE_NONE, WEB_POINT_WAYPOINT, 99999, NAN, NAN, &why));
    check_true(test, "web routes: a position out of range refused",
               !web_route_add(*book, route.slot, ROUTE_NONE, WEB_POINT_POSITION, 0, 95, 0, &why));

    book->route(route.slot, &route);
    route_point_t first;
    route_point_t second;
    const bool read = book->point(route.first, &first) && book->point(first.next, &second);
    check_true(test, "web routes: two points, the origin's copy first, then the waypoint",
               route.count == 2 && read && second.waypoint == palma.number);
    check_true(test, "web routes: a typed position put in last",
               web_route_add(*book, route.slot, second.slot, WEB_POINT_POSITION, 0, 38.9, 1.43, &why) &&
               book->route(route.slot, &route) && route.count == 3);

    uint32_t parts = 0;
    check_true(test, "web routes: parts under 10 nm refused", !web_route_split(*book, first.slot, 5, &parts, &why));
    check_true(test, "web routes: the first leg, some 110 nm, split in two",
               web_route_split(*book, first.slot, 100, &parts, &why) && parts == 2 &&
               book->route(route.slot, &route) && route.count == 4);
    check_true(test, "web routes: followed from the first point",
               web_route_follow(*book, route.slot, route.first, &why) && book->route(route.slot, &route) &&
               route.active);
    check_true(test, "web routes: the next leg travelled", web_route_next(*book, &why));
    check_true(test, "web routes: no longer followed", web_route_stop(*book, &why) &&
                                                       book->route(route.slot, &route) && !route.active);
    check_true(test, "web routes: the last point taken out",
               web_route_remove(*book, route.last, &why) && book->route(route.slot, &route) && route.count == 3);
    check_true(test, "web routes: the route deleted", web_route_delete(*book, route.slot, &why) &&
                                                      book->routeCount() == 0);
    check_true(test, "web routes: no such route refused", !web_route_delete(*book, route.slot, &why));

    unlink_own_file(working_path(MAIN_ROUTES));
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));
    use_self_test_files(false);
}
