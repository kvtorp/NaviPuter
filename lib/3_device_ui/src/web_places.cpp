//
// Origin, destination and the waypoints from the web view (todo 4.6; the user, 2026-12-28; info/web-view.md): the
// places set as the device's own pages set them, typed, from the fix, a waypoint or a place of a collection, or cleared;
// the navigator's waypoints added, changed and deleted, one a route holds kept for its routes; and the collections,
// the background waypoints, read by page or found by name. Each by the device's own Places, WaypointLibrary and
// RouteBook, which the web view's boot initialises before WiFi takes the heap
//
//     GET  /api/places                 origin, destination and fix
//     POST /api/places?which=origin|destination&from=typed&lat=&lon=
//                                      &from=fix, &from=waypoint&number=, &from=collection&c=&slot=, &from=clear
//     GET  /api/waypoints              the navigator's waypoints: number, name, description, place, provenance
//     POST /api/waypoints?do=add&name=&lat=&lon=, do=change&number=&name=&lat=&lon=, do=delete&number=,
//                         do=save&from=fix|origin&name=, do=copy&c=&slot=[&name=]
//     GET  /api/collections            the collections: label, count, whether present and found by name
//     GET  /api/collection?c=&from=&count=    a page of a collection's places
//                         ?c=&find=           the places whose names begin with it, at most six
//

#include "device_ui.h"
#include <web_server.h>
#include <places.h>
#include <waypoint_library.h>
#include <waypoints.h>
#include <route_book.h>
#include <collections.h>
#include <geodesy.h>
#include <logging.h>
#include <self_test.h>
#include <cJSON.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <memory>

// The most places of a collection in one page
static constexpr uint32_t COLLECTION_PAGE_MOST = 500;

// Text as the inside of a JSON string: a quote, a backslash or a control character made a question mark
static void places_plain(char *out, const size_t size, const char *text) {
    size_t at = 0;

    for (const char *c = text; *c != '\0' && at + 1 < size; c++) {
        out[at++] = *c == '"' || *c == '\\' || (uint8_t) *c < 0x20 ? '?' : *c;
    }

    out[at] = '\0';
}

static const char *waypoint_provenance_name(const waypoint_provenance_t provenance) {
    switch (provenance) {
        case WAYPOINT_FROM_FIX: return "fix";
        case WAYPOINT_FROM_ORIGIN: return "origin";
        case WAYPOINT_MERGED: return "merged";
        case WAYPOINT_CALCULATED: return "calculated";
        case WAYPOINT_COLLECTION: return "collection";
        default: return "typed";
    }
}

static bool valid_place(const double latitude, const double longitude) {
    return isfinite(latitude) && isfinite(longitude) && fabs(latitude) <= 90 && fabs(longitude) <= 180;
}

static file_string name_of(const char *text) {
    file_string name = {};
    strncpy(name.buffer, text, FILE_STRING_LENGTH);
    return name;
}


// ************** The places

bool web_place_typed(Places &where, const bool origin, const double latitude, const double longitude,
                     const char **why) {
    if (!valid_place(latitude, longitude)) {
        *why = "A latitude from -90 to 90 and a longitude from -180 to 180";
        return false;
    }

    const position_coords position = position_at_lat_lon(latitude, longitude);
    const bool saved = origin ? where.setOrigin(position, PROVIDED) : where.setDestination(position, PROVIDED);

    if (!saved) {
        LOG_ERROR("ER2032", "Web: the %s could not be set", origin ? "origin" : "destination");
        *why = "Could not be saved";
        return false;
    }

    LOG_STATUS("Web: %s set to %.5f %.5f", origin ? "origin" : "destination", latitude, longitude);
    return true;
}

bool web_place_from_fix(Places &where, const bool origin, const char **why) {
    const position_p fix = where.fix();

    if (fix.provenance == NOT_SET) {
        *why = "No fix";
        return false;
    }

    const bool saved = origin ? where.setOrigin(fix.position, fix.provenance, WAYPOINT_FROM_FIX)
                              : where.setDestination(fix.position, fix.provenance, WAYPOINT_FROM_FIX);

    if (!saved) {
        LOG_ERROR("ER2033", "Web: the %s could not be set from the fix", origin ? "origin" : "destination");
        *why = "Could not be saved";
        return false;
    }

    LOG_STATUS("Web: %s set from the fix", origin ? "origin" : "destination");
    return true;
}

bool web_place_from_waypoint(WaypointLibrary &library, Places &where, const bool origin, const uint32_t number,
                             const char **why) {
    waypoint_t chosen;

    if (!library.findNumber(number, &chosen) || is_place_number(chosen.number)) {
        *why = "No such waypoint";
        return false;
    }

    const bool saved = origin ? where.setOrigin(chosen.position, PROVIDED, chosen.provenance, chosen.description)
                              : where.setDestination(chosen.position, PROVIDED, chosen.provenance, chosen.description);

    if (!saved) {
        LOG_ERROR("ER2034", "Web: the %s could not be set from WP%lu", origin ? "origin" : "destination",
                  (unsigned long) number);
        *why = "Could not be saved";
        return false;
    }

    LOG_STATUS("Web: %s set from WP%lu %s", origin ? "origin" : "destination", (unsigned long) number,
               chosen.name.buffer);
    return true;
}

static bool collection_place(const uint8_t number, const uint32_t slot, waypoint_t *place, const char **why) {
    if (number >= COLLECTION_COUNT || !collection(number).present() || !collection(number).get(slot, place)) {
        *why = "No such place";
        return false;
    }

    return true;
}

bool web_place_from_collection(Places &where, const bool origin, const uint8_t number, const uint32_t slot,
                               const char **why) {
    waypoint_t chosen;

    if (!collection_place(number, slot, &chosen, why)) {
        return false;
    }

    const bool saved = origin ? where.setOrigin(chosen.position, PROVIDED, WAYPOINT_COLLECTION, chosen.description)
                              : where.setDestination(chosen.position, PROVIDED, WAYPOINT_COLLECTION,
                                                     chosen.description);

    if (!saved) {
        LOG_ERROR("ER2035", "Web: the %s could not be set from a place of %s", origin ? "origin" : "destination",
                  collection(number).label());
        *why = "Could not be saved";
        return false;
    }

    LOG_STATUS("Web: %s set from %s %s", origin ? "origin" : "destination", collection(number).label(),
               chosen.name.buffer);
    return true;
}

bool web_place_clear(Places &where, const bool origin, const char **why) {
    const bool cleared = origin ? where.clearOrigin() : where.clearDestination();

    if (!cleared) {
        LOG_ERROR("ER2036", "Web: the %s could not be cleared", origin ? "origin" : "destination");
        *why = "Could not be cleared";
        return false;
    }

    LOG_STATUS("Web: %s cleared", origin ? "origin" : "destination");
    return true;
}


// ************** The waypoints

bool web_waypoint_add(WaypointLibrary &library, const char *name, const double latitude, const double longitude,
                      const waypoint_provenance_t provenance, const waypoint_description_t &description,
                      waypoint_t *added, const char **why) {
    if (!valid_place(latitude, longitude)) {
        *why = "A latitude from -90 to 90 and a longitude from -180 to 180";
        return false;
    }

    waypoint_t waypoint;
    waypoint.name = name_of(name);
    waypoint.position = position_at_lat_lon(latitude, longitude);
    waypoint.provenance = provenance;
    waypoint.description = description;

    if (!library.add(&waypoint)) {
        LOG_ERROR("ER2037", "Web: the waypoint %s could not be added", waypoint.name.buffer);
        *why = "Not added: a name is needed";
        return false;
    }

    LOG_STATUS("Web: WP%lu %s added", (unsigned long) waypoint.number, waypoint.name.buffer);
    *added = waypoint;
    return true;
}

bool web_waypoint_change(WaypointLibrary &library, const uint32_t number, const char *name, const double latitude,
                         const double longitude, waypoint_t *changed, const char **why) {
    waypoint_t waypoint;

    if (!library.findNumber(number, &waypoint) || is_place_number(number) || waypoint.routeOnly) {
        *why = "No such waypoint";
        return false;
    }

    if (!valid_place(latitude, longitude)) {
        *why = "A latitude from -90 to 90 and a longitude from -180 to 180";
        return false;
    }

    const position_coords before = waypoint.position;
    waypoint.name = name_of(name);
    waypoint.position = position_at_lat_lon(latitude, longitude);

    // A position moved is the navigator's now; a name alone keeps where it came from
    if (fabs(before.latitude - latitude) > 1e-9 || fabs(before.longitude - longitude) > 1e-9) {
        waypoint.provenance = WAYPOINT_TYPED;
    }

    if (!library.change(&waypoint)) {
        LOG_ERROR("ER2038", "Web: WP%lu could not be changed", (unsigned long) number);
        *why = "Not changed: a name is needed";
        return false;
    }

    LOG_STATUS("Web: WP%lu changed to %s at %.5f %.5f", (unsigned long) number, waypoint.name.buffer, latitude,
               longitude);
    *changed = waypoint;
    return true;
}

// Deleted, as the device's own page deletes it: one a route holds kept for its routes (kept true)
bool web_waypoint_delete(WaypointLibrary &library, RouteBook &book, const uint32_t number, bool *kept,
                         const char **why) {
    waypoint_t waypoint;

    if (!library.findNumber(number, &waypoint) || is_place_number(number) || waypoint.routeOnly) {
        *why = "No such waypoint";
        return false;
    }

    if (!book.deleteWaypoint(waypoint.slot, kept)) {
        LOG_ERROR("ER2039", "Web: WP%lu could not be deleted", (unsigned long) number);
        *why = "Could not be deleted";
        return false;
    }

    LOG_STATUS("Web: WP%lu %s deleted%s", (unsigned long) number, waypoint.name.buffer,
               *kept ? ", kept for its routes" : "");
    return true;
}


// ************** The answers

static void reply_place(const char *name, const position_p &place, const waypoint_description_t &description,
                        const bool last) {
    char text[WAYPOINTS_DESCRIPTION_LENGTH + 1];
    char line[200];
    places_plain(text, sizeof(text), description.buffer);
    snprintf(line, sizeof(line), "\"%s\":{\"provenance\":\"%s\",\"latitude\":%.6f,\"longitude\":%.6f,"
             "\"description\":\"%s\"}%s", name,
             place.provenance == PROVIDED ? "set" : place.provenance == CALCULATED ? "calculated" : "none",
             place.position.latitude, place.position.longitude, text, last ? "" : ",");
    web_reply(line);
}

static void send_places_state() {
    web_reply_begin("application/json");
    web_reply("{");
    reply_place("origin", places.origin(), places.description(true), false);
    reply_place("destination", places.destination(), places.description(false), false);
    reply_place("fix", places.fix(), waypoint_description_t(), true);
    web_reply("}");
    web_reply_end();
}

static bool argument_double(const char *name, double *value) {
    char text[24] = {};
    const bool found = web_argument(name, text, sizeof(text));
    char *end = nullptr;
    *value = strtod(text, &end);
    return found && end != text && *end == '\0';
}

static bool argument_unsigned(const char *name, uint32_t *value) {
    char text[16] = {};
    const bool found = web_argument(name, text, sizeof(text));
    char *end = nullptr;
    *value = (uint32_t) strtoul(text, &end, 10);
    return found && end != text && *end == '\0';
}

// /api/places: GET the places; POST one set or cleared, answered with the places as they then are
static void send_places() {
    if (!web_posted()) {
        send_places_state();
        return;
    }

    char which[16] = {};
    char from[16] = {};
    web_argument("which", which, sizeof(which));
    web_argument("from", from, sizeof(from));
    const bool origin = strcmp(which, "origin") == 0;
    const char *why = "from= is typed, fix, waypoint, collection or clear";
    bool done = false;
    double latitude = NAN;
    double longitude = NAN;
    uint32_t number = 0;
    uint32_t slot = 0;

    if (!origin && strcmp(which, "destination") != 0) {
        why = "which= is origin or destination";
    } else if (strcmp(from, "typed") == 0) {
        const bool given = argument_double("lat", &latitude) && argument_double("lon", &longitude);
        why = "lat= and lon=, degrees";
        done = given && web_place_typed(places, origin, latitude, longitude, &why);
    } else if (strcmp(from, "fix") == 0) {
        done = web_place_from_fix(places, origin, &why);
    } else if (strcmp(from, "waypoint") == 0) {
        why = "number=, the waypoint's";
        done = argument_unsigned("number", &number) && web_place_from_waypoint(waypointLibrary, places, origin,
                                                                               number, &why);
    } else if (strcmp(from, "collection") == 0) {
        why = "c= and slot=";
        done = argument_unsigned("c", &number) && argument_unsigned("slot", &slot) && number < 256 &&
               web_place_from_collection(places, origin, (uint8_t) number, slot, &why);
    } else if (strcmp(from, "clear") == 0) {
        done = web_place_clear(places, origin, &why);
    }

    if (!done) {
        web_reply_error(409, why);
        return;
    }

    send_places_state();
}

// The navigator's waypoints, as the device's finder has them: not deleted, not a route's own, not a place
static void send_waypoint_list() {
    const bool opened = mainWaypoints.begin();
    web_reply_begin("application/json");
    web_reply("[");
    bool first = true;
    char line[300];

    for (uint32_t slot = 0; opened && slot < mainWaypoints.slotCount(); slot++) {
        waypoint_t waypoint;
        const bool read = mainWaypoints.get(slot, &waypoint);

        if (!read || waypoint.deleted || waypoint.routeOnly || is_place_number(waypoint.number) ||
            waypoint.name.buffer[0] == '\0') {
            continue;
        }

        char name[FILE_STRING_LENGTH + 1];
        char description[WAYPOINTS_DESCRIPTION_LENGTH + 1];
        places_plain(name, sizeof(name), waypoint.name.buffer);
        places_plain(description, sizeof(description), waypoint.description.buffer);
        snprintf(line, sizeof(line), "%s{\"number\":%lu,\"name\":\"%s\",\"description\":\"%s\",\"latitude\":%.6f,"
                 "\"longitude\":%.6f,\"provenance\":\"%s\"}", first ? "" : ",", (unsigned long) waypoint.number, name,
                 description, waypoint.position.latitude, waypoint.position.longitude,
                 waypoint_provenance_name(waypoint.provenance));
        web_reply(line);
        first = false;
    }

    mainWaypoints.end();
    web_reply("]");
    web_reply_end();
}

// /api/waypoints: GET the list; POST a change, answered with the list as it then is
static void send_waypoints() {
    if (!web_posted()) {
        send_waypoint_list();
        return;
    }

    char what[8] = {};
    char name[FILE_STRING_LENGTH * 2] = {};
    char from[8] = {};
    web_argument("do", what, sizeof(what));
    web_argument("name", name, sizeof(name));
    web_argument("from", from, sizeof(from));
    const char *why = "do= is add, change, delete, save or copy";
    bool done = false;
    double latitude = NAN;
    double longitude = NAN;
    uint32_t number = 0;
    uint32_t slot = 0;
    waypoint_t waypoint;

    if (strcmp(what, "add") == 0) {
        why = "name=, lat= and lon=";
        done = argument_double("lat", &latitude) && argument_double("lon", &longitude) &&
               web_waypoint_add(waypointLibrary, name, latitude, longitude, WAYPOINT_TYPED, waypoint_description_t(),
                                &waypoint, &why);
    } else if (strcmp(what, "change") == 0) {
        why = "number=, name=, lat= and lon=";
        done = argument_unsigned("number", &number) && argument_double("lat", &latitude) &&
               argument_double("lon", &longitude) &&
               web_waypoint_change(waypointLibrary, number, name, latitude, longitude, &waypoint, &why);
    } else if (strcmp(what, "delete") == 0) {
        bool kept = false;
        why = "number=";
        done = argument_unsigned("number", &number) &&
               web_waypoint_delete(waypointLibrary, routeBook, number, &kept, &why);
    } else if (strcmp(what, "save") == 0) {
        const bool fromFix = strcmp(from, "fix") == 0;
        const position_p place = fromFix ? places.fix() : places.origin();
        why = fromFix ? "No fix to save" : "No origin to save";

        if (place.provenance != NOT_SET && (fromFix || strcmp(from, "origin") == 0)) {
            const waypoint_provenance_t provenance = place.provenance == CALCULATED ? WAYPOINT_CALCULATED :
                                                     fromFix ? WAYPOINT_FROM_FIX : WAYPOINT_FROM_ORIGIN;
            done = web_waypoint_add(waypointLibrary, name, place.position.latitude, place.position.longitude,
                                    provenance, fromFix ? waypoint_description_t() : places.description(true),
                                    &waypoint, &why);
        }
    } else if (strcmp(what, "copy") == 0) {
        why = "c= and slot=";
        waypoint_t place;
        done = argument_unsigned("c", &number) && argument_unsigned("slot", &slot) && number < 256 &&
               collection_place((uint8_t) number, slot, &place, &why) &&
               web_waypoint_add(waypointLibrary, name[0] != '\0' ? name : place.name.buffer, place.position.latitude,
                                place.position.longitude, WAYPOINT_COLLECTION, place.description, &waypoint, &why);
    }

    if (!done) {
        web_reply_error(409, why);
        return;
    }

    send_waypoint_list();
}

static void send_collections() {
    web_reply_begin("application/json");
    web_reply("[");
    char line[160];

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        Collection &places = collection(number);
        const bool present = places.present();
        snprintf(line, sizeof(line), "%s{\"c\":%u,\"label\":\"%s\",\"present\":%s,\"named\":%s,\"count\":%lu}",
                 number > 0 ? "," : "", (unsigned) number, places.label(), present ? "true" : "false",
                 places.hasIndex() ? "true" : "false", (unsigned long) (present ? places.count() : 0));
        web_reply(line);
    }

    web_reply("]");
    web_reply_end();
}

static void reply_collection_place(const uint32_t slot, const waypoint_t &place, bool *first) {
    char name[FILE_STRING_LENGTH + 1];
    char description[WAYPOINTS_DESCRIPTION_LENGTH + 1];
    char line[260];
    places_plain(name, sizeof(name), place.name.buffer);
    places_plain(description, sizeof(description), place.description.buffer);
    snprintf(line, sizeof(line), "%s{\"slot\":%lu,\"number\":%lu,\"name\":\"%s\",\"description\":\"%s\","
             "\"latitude\":%.6f,\"longitude\":%.6f}", *first ? "" : ",", (unsigned long) slot,
             (unsigned long) place.number, name, description, place.position.latitude, place.position.longitude);
    web_reply(line);
    *first = false;
}

// /api/collection: a page of a collection's places, or those found by the start of a name
static void send_collection() {
    uint32_t number = 0;
    char find[FILE_STRING_LENGTH * 2] = {};

    if (!argument_unsigned("c", &number) || number >= COLLECTION_COUNT || !collection((uint8_t) number).present()) {
        web_reply_error(404, "No such collection on the card");
        return;
    }

    Collection &places = collection((uint8_t) number);
    const uint32_t count = places.count();
    bool first = true;
    waypoint_t place;
    char line[96];

    if (web_argument("find", find, sizeof(find))) {
        const index_result_t found = places.lookup(places.sanitise(name_of(find)));
        snprintf(line, sizeof(line), "{\"c\":%lu,\"count\":%lu,\"from\":0,\"places\":[", (unsigned long) number,
                 (unsigned long) count);
        web_reply_begin("application/json");
        web_reply(line);

        for (int n = 0; n < found.count; n++) {
            if (places.get(found.results[n], &place, true)) {
                reply_collection_place(found.results[n], place, &first);
            }
        }
    } else {
        uint32_t from = 0;
        uint32_t asked = 200;
        argument_unsigned("from", &from);
        argument_unsigned("count", &asked);
        const uint32_t start = from < count ? from : count;
        const uint32_t most = asked < COLLECTION_PAGE_MOST ? asked : COLLECTION_PAGE_MOST;
        const uint32_t end = count - start < most ? count : start + most;
        snprintf(line, sizeof(line), "{\"c\":%lu,\"count\":%lu,\"from\":%lu,\"places\":[", (unsigned long) number,
                 (unsigned long) count, (unsigned long) start);
        web_reply_begin("application/json");
        web_reply(line);

        for (uint32_t slot = start; slot < end; slot++) {
            if (places.get(slot, &place, true)) {
                reply_collection_place(slot, place, &first);
            }
        }
    }

    places.close();
    web_reply("]}");
    web_reply_end();
}

void web_places_routes() {
    web_route("/api/places", send_places);
    web_route("/api/waypoints", send_waypoints);
    web_route("/api/collections", send_collections);
    web_route("/api/collection", send_collection);
}


// ************** The self test

/*
 * On the self test's own files: a waypoint added, renamed and moved, the origin and destination set from it, typed and
 * cleared, a waypoint a route holds kept for it when deleted, the ranges refused
 */
void test_web_places(self_test_t *test) {
    const bool folderMade = use_self_test_files(true);

    if (!check_true(test, "web places: the self test's folders", folderMade)) {
        use_self_test_files(false);
        return;
    }

    unlink_own_file(working_path(MAIN_ROUTES));
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));

    std::unique_ptr<WaypointLibrary> library(new (std::nothrow) WaypointLibrary());
    std::unique_ptr<Places> where(library != nullptr ? new (std::nothrow) Places(*library) : nullptr);
    std::unique_ptr<RouteBook> book(where != nullptr ? new (std::nothrow) RouteBook(*library, *where) : nullptr);

    if (!check_true(test, "web places: memory for the test's library, places and route book", book != nullptr)) {
        use_self_test_files(false);
        return;
    }

    library->initialise();
    const char *why = "";
    waypoint_t palma;
    waypoint_t found;
    check_true(test, "web places: a waypoint added", web_waypoint_add(*library, "Palma", 39.5, 2.6, WAYPOINT_TYPED,
                                                                      waypoint_description_t(), &palma, &why));
    check_true(test, "web places: a place out of range refused",
               !web_waypoint_add(*library, "Nowhere", 91, 0, WAYPOINT_TYPED, waypoint_description_t(), &found, &why));
    check_true(test, "web places: an empty name refused",
               !web_waypoint_add(*library, "", 10, 10, WAYPOINT_TYPED, waypoint_description_t(), &found, &why));
    check_true(test, "web places: renamed and moved, found by its new name",
               web_waypoint_change(*library, palma.number, "Palma Bay", 39.55, 2.63, &found, &why) &&
               library->findName(name_of("Palma Bay"), &found) && found.number == palma.number &&
               fabs(found.position.latitude - 39.55) < 1e-9);

    check_true(test, "web places: the origin set from the waypoint",
               web_place_from_waypoint(*library, *where, true, palma.number, &why) &&
               fabs(where->origin().position.latitude - 39.55) < 1e-9);
    check_true(test, "web places: the destination typed",
               web_place_typed(*where, false, 41.38, 2.18, &why) && where->destination().provenance == PROVIDED);
    check_true(test, "web places: a destination out of range refused", !web_place_typed(*where, false, 0, 181, &why));
    check_true(test, "web places: no such waypoint refused",
               !web_place_from_waypoint(*library, *where, true, 99999, &why));
    check_true(test, "web places: the destination cleared",
               web_place_clear(*where, false, &why) && where->destination().provenance == NOT_SET);

    route_t route;
    route_point_t point;
    bool kept = false;
    const bool routed = book->newRoute(name_of("Test"), &route) &&
                        book->addWaypoint(route.slot, ROUTE_NONE, palma.number, &point);
    check_true(test, "web places: a waypoint a route holds, deleted, kept for the route",
               routed && web_waypoint_delete(*library, *book, palma.number, &kept, &why) && kept &&
               !library->findName(name_of("Palma Bay"), &found));
    check_true(test, "web places: deleted, no longer changed",
               !web_waypoint_change(*library, palma.number, "Again", 39, 2, &found, &why));

    unlink_own_file(working_path(MAIN_ROUTES));
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));
    use_self_test_files(false);
}
