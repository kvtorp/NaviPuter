#include "route_book_test.h"
#include <memory>
#include <new>
#include "route_book.h"
#include <waypoint_library.h>
#include <places.h>
#include <persistence.h>
#include <self_test.h>
#include <geodesy.h>
#include <string.h>

static waypoint_t make_waypoint(const char *name, const double latitude, const double longitude) {
    waypoint_t waypoint;
    strncpy(waypoint.name.buffer, name, FILE_STRING_LENGTH);
    waypoint.position = position_at_lat_lon(latitude, longitude);
    return waypoint;
}

static file_string name_of(const char *text) {
    file_string name = {};
    strncpy(name.buffer, text, FILE_STRING_LENGTH);
    return name;
}

// The waypoint numbers of a route's points, walked from the first forwards, or from the last backwards; false if a
// link leads to no point of the route, or the walk is longer than the count
static bool walk(RouteBook &book, const uint32_t routeSlot, const bool forwards, uint32_t *numbers, uint32_t *count) {
    route_t route;
    route_point_t point;
    *count = 0;

    if (!book.route(routeSlot, &route)) {
        return false;
    }

    for (uint32_t at = forwards ? route.first : route.last; at != ROUTE_NONE; at = forwards ? point.next
                                                                                           : point.previous) {
        const bool read = book.point(at, &point) && point.route == routeSlot && *count < route.count;

        if (!read) {
            return false;
        }

        numbers[(*count)++] = point.waypoint;
    }

    return *count == route.count;
}

// The route's points, both ways, are these waypoints in this order
static bool holds(RouteBook &book, const uint32_t routeSlot, const uint32_t *expected, const uint32_t count) {
    uint32_t forwards[8] = {};
    uint32_t backwards[8] = {};
    uint32_t forwardCount = 0;
    uint32_t backwardCount = 0;

    const bool walked = walk(book, routeSlot, true, forwards, &forwardCount) &&
                        walk(book, routeSlot, false, backwards, &backwardCount);
    bool same = walked && forwardCount == count && backwardCount == count;

    for (uint32_t n = 0; same && n < count; n++) {
        same = forwards[n] == expected[n] && backwards[count - 1 - n] == expected[n];
    }

    return same;
}

// An ocean leg split along its great circle: Gibraltar to New York, some 3100 nm, in parts of at most 100. A function
// of its own, so that its waypoints are off the stack of the rest
static void test_split(self_test_t *test, WaypointLibrary &library, RouteBook &book) {
    waypoint_t gibraltar = make_waypoint("Gibraltar", 36.1400, -5.3500);
    waypoint_t newYork = make_waypoint("New York", 40.7000, -74.0000);
    route_t ocean;
    route_point_t start;
    route_point_t end;
    const bool oceanMade = library.add(&gibraltar) && library.add(&newYork) &&
                           book.newRoute(name_of("Ocean"), &ocean) &&
                           book.addWaypoint(ocean.slot, ROUTE_NONE, gibraltar.number, &start) &&
                           book.addWaypoint(ocean.slot, start.slot, newYork.number, &end);
    const geodesic_t whole = geodesic_inverse(gibraltar.position, newYork.position);
    leg_ways_t ways;
    const bool waysKnown = oceanMade && book.legWays(start.slot, &ways);
    check_true(test, "routes: an ocean leg's great circle, the geodesic, shorter than its rhumb line by some 2%",
               waysKnown && fabs(ways.greatCircle.distance - whole.distance) < 1e-9 &&
               ways.rhumbDistance > ways.greatCircle.distance * 1.01 &&
               ways.rhumbDistance < ways.greatCircle.distance * 1.05);
    const uint32_t expectedParts = (uint32_t) ceil(whole.distance / GREAT_CIRCLE_DEFAULT_PART_NM);
    uint32_t parts = 0;
    const bool split = oceanMade && book.splitLeg(start.slot, GREAT_CIRCLE_DEFAULT_PART_NM, &parts);
    const bool reread = book.route(ocean.slot, &ocean) && book.point(start.slot, &start);
    check_true(test, "routes: a great circle leg split, a point for each part's end between",
               split && reread && parts == expectedParts && parts > 1 && ocean.count == parts + 1);

    // Each part the same length along the great circle, together the whole; each point a calculated route-only one
    route_point_t at;
    waypoint_t previous = gibraltar;
    waypoint_t here;
    double total = 0;
    bool even = reread;

    for (uint32_t slot = start.next; even && book.point(slot, &at) && book.pointWaypoint(at, &here);
         slot = at.next) {
        const double part = geodesic_inverse(previous.position, here.position).distance;
        total += part;
        even = fabs(part - whole.distance / parts) < 1e-6 &&
               (here.number == newYork.number || (here.routeOnly && here.provenance == WAYPOINT_CALCULATED));
        previous = here;

        if (at.next == ROUTE_NONE) {
            break;
        }
    }

    check_true(test, "routes: the parts of equal length, calculated waypoints for the route",
               even && fabs(total - whole.distance) < 1e-5);

}

// A route of three points followed from the first, leg by leg to the end: legs its points, ends their positions. A
// function of its own, so that its legs are off the stack of the rest
static void test_following(self_test_t *test, Places &testPlaces, RouteBook &book, const uint32_t routeSlot,
                           const route_point_t *legs, const position_coords *ends) {
    const double odometer = Persistence.getOdometer();
    const route_leg_t started = book.follow(routeSlot, legs[0].slot);
    route_t active;
    check_true(test, "routes: followed, the origin the first point, the destination the second",
               started.started && started.saved && testPlaces.origin().position.latitude == ends[0].latitude &&
               testPlaces.destination().position.latitude == ends[1].latitude &&
               book.activeRoute(&active) && active.slot == routeSlot && active.heading == legs[1].slot);

    const route_leg_t second = book.nextLeg();
    double course = 0;
    double expectedLeg = 0;
    loxodrome_course_distance(ends[0], ends[1], &course, &expectedLeg);
    check_true(test, "routes: next leg, the leg on the odometer, the destination the origin, the next point ahead",
               second.started && second.travel.travelled && fabs(second.travel.leg - expectedLeg) < 1e-9 &&
               testPlaces.origin().position.latitude == ends[1].latitude &&
               testPlaces.destination().position.latitude == ends[2].latitude &&
               book.activeRoute(&active) && active.heading == legs[2].slot);

    const route_leg_t done = book.nextLeg();
    check_true(test, "routes: past the last point, the route done, no longer followed, no destination",
               done.finished && !book.activeRoute(&active) &&
               testPlaces.origin().position.latitude == ends[2].latitude &&
               testPlaces.destination().provenance == NOT_SET);

    Persistence.setOdometer(odometer);
    save_persistence();
}

static void wrap_test_routes(self_test_t *test, WaypointLibrary &library, Places &testPlaces, RouteBook &book) {
    waypoint_t palma = make_waypoint("Palma", 39.5600, 2.6300);
    waypoint_t cabrera = make_waypoint("Cabrera", 39.1500, 2.9333);
    waypoint_t ibiza = make_waypoint("Ibiza", 38.9100, 1.4400);
    const bool added = library.add(&palma) && library.add(&cabrera) && library.add(&ibiza);

    route_t route;
    const bool made = added && book.newRoute(name_of("Med"), &route);
    check_true(test, "routes: a route made, numbered 1, no points",
               made && route.number == 1 && route.count == 0 && route.first == ROUTE_NONE && book.routeCount() == 1);

    // Palma, then Ibiza after it, then Cabrera inserted between them
    route_point_t first;
    route_point_t last;
    route_point_t middle;
    const bool pointsAdded = book.addWaypoint(route.slot, ROUTE_NONE, palma.number, &first) &&
                             book.addWaypoint(route.slot, first.slot, ibiza.number, &last) &&
                             book.addWaypoint(route.slot, first.slot, cabrera.number, &middle);
    const uint32_t threeExpected[] = { palma.number, cabrera.number, ibiza.number };
    check_true(test, "routes: a point inserted between two, the list the same both ways",
               pointsAdded && holds(book, route.slot, threeExpected, 3));

    route_t read;
    check_true(test, "routes: every change raises the route's version",
               book.route(route.slot, &read) && read.version == 4 && read.count == 3);

    route_point_t missing;
    check_true(test, "routes: a waypoint that is not there not added",
               !book.addWaypoint(route.slot, ROUTE_NONE, 999, &missing));

    // Cabrera deleted by the navigator while the route holds it: kept for the route, found by number, not by name
    bool kept = false;
    waypoint_t found;
    const bool deleted = book.deleteWaypoint(cabrera.slot, &kept);
    check_true(test, "routes: a waypoint a route holds, deleted, kept for the route alone",
               deleted && kept && library.findNumber(cabrera.number, &found) && found.routeOnly &&
               !library.findName(name_of("Cabrera"), &found));

    // The point taken out: the waypoint, held by no route now, goes
    const bool pointRemoved = book.removePoint(middle.slot);
    const uint32_t twoExpected[] = { palma.number, ibiza.number };
    check_true(test, "routes: a point removed, the list closed round it",
               pointRemoved && holds(book, route.slot, twoExpected, 2));
    check_true(test, "routes: the route-only waypoint gone with its last point",
               !library.findNumber(cabrera.number, &found));

    // A waypoint no route holds, deleted: gone at once
    waypoint_t lone = make_waypoint("Lone rock", 39.0, 2.0);
    const bool loneDeleted = library.add(&lone) && book.deleteWaypoint(lone.slot, &kept);
    check_true(test, "routes: a waypoint no route holds, deleted, gone",
               loneDeleted && !kept && !library.findNumber(lone.number, &found));

    // The origin copied in at the end, as a waypoint for the route alone
    const position_coords harbour = position_at_lat_lon(38.7000, 1.4500);
    route_point_t copied;
    const bool originCopied = testPlaces.setOrigin(harbour, PROVIDED) &&
                              book.addPlace(route.slot, last.slot, true, &copied);
    waypoint_t copy;
    const bool copyFound = originCopied && book.pointWaypoint(copied, &copy);
    check_true(test, "routes: the origin copied in, a route-only waypoint named after the route",
               copyFound && copy.routeOnly && strcmp(copy.name.buffer, "Med-3") == 0 &&
               copy.position.latitude == harbour.latitude);

    // Followed from the first point: Palma to Ibiza, then Ibiza to the copy, then done
    const route_point_t legs[] = { first, last, copied };
    const position_coords ends[] = { palma.position, ibiza.position, harbour };
    test_following(test, testPlaces, book, route.slot, legs, ends);

    // A second route sharing Palma: the first removed, its copy goes, Palma stays for the other
    route_t other;
    route_point_t shared;
    const bool otherMade = book.newRoute(name_of("Back"), &other) &&
                           book.addWaypoint(other.slot, ROUTE_NONE, palma.number, &shared);
    const bool routeRemoved = otherMade && book.removeRoute(route.slot);
    check_true(test, "routes: a route removed, its own waypoint gone, an ordinary one kept",
               routeRemoved && book.routeCount() == 1 && !library.findNumber(copy.number, &found) &&
               library.findNumber(palma.number, &found) && !found.routeOnly && book.pointsNaming(palma.number) == 1);

    // Its slots free: the next route and point take them, the file no longer
    route_t third;
    route_point_t reused;
    const bool thirdMade = book.newRoute(name_of("Third"), &third) &&
                           book.addWaypoint(third.slot, ROUTE_NONE, ibiza.number, &reused);
    check_true(test, "routes: freed slots taken again, numbered on", thirdMade && third.number == 3 &&
               third.slot < 6 && reused.slot < 6);

    // A short leg, Ibiza to Palma, is left as it is; the last point has no leg to split
    route_point_t palmaAgain;
    uint32_t parts = 0;
    const bool shortMade = book.addWaypoint(third.slot, reused.slot, palma.number, &palmaAgain);
    const bool shortSplit = shortMade && book.splitLeg(reused.slot, GREAT_CIRCLE_DEFAULT_PART_NM, &parts);
    check_true(test, "routes: a leg under 100 nm left as one",
               shortSplit && parts == 1 && book.route(third.slot, &third) && third.count == 2);
    check_true(test, "routes: no leg after the last point",
               !book.splitLeg(palmaAgain.slot, GREAT_CIRCLE_DEFAULT_PART_NM, &parts));
}

void test_routes(self_test_t *test) {
    const bool folderMade = use_self_test_files(true);

    if (!check_true(test, "routes: the self test's folders", folderMade)) {
        use_self_test_files(false);
        return;
    }

    unlink_own_file(working_path(MAIN_ROUTES));
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));

    // From the heap, some 4 KB: on the stack, they left too little under them for the split's waypoints and index
    std::unique_ptr<WaypointLibrary> library(new (std::nothrow) WaypointLibrary());

    if (!check_true(test, "routes: memory for the test's waypoint library", library != nullptr)) {
        use_self_test_files(false);
        return;
    }

    library->initialise();
    std::unique_ptr<Places> testPlaces(new (std::nothrow) Places(*library));
    std::unique_ptr<RouteBook> book(testPlaces != nullptr ? new (std::nothrow) RouteBook(*library, *testPlaces)
                                                          : nullptr);

    if (!check_true(test, "routes: memory for the test's places and route book", book != nullptr)) {
        use_self_test_files(false);
        return;
    }

    check_true(test, "routes: none at first", book->routeCount() == 0);
    wrap_test_routes(test, *library, *testPlaces, *book);
    test_split(test, *library, *book);

    unlink_own_file(working_path(MAIN_ROUTES));
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));
    use_self_test_files(false);
}
