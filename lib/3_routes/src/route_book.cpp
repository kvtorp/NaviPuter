#include "route_book.h"
#include <waypoint_library.h>
#include <places.h>
#include <string.h>
#include <stdlib.h>
#include <geodesy.h>

RouteBook routeBook = RouteBook(waypointLibrary, ::places);


// ************** Reading

bool RouteBook::findRoute(const uint32_t from, route_t *route) {
    const bool found = file.begin() && file.findRoute(from, route);
    file.end();

    return found;
}

uint32_t RouteBook::routeCount() {
    route_t found;
    uint32_t count = 0;
    const bool opened = file.begin();

    for (uint32_t slot = 0; opened && file.findRoute(slot, &found); slot = found.slot + 1) {
        count++;
    }

    file.end();
    return count;
}

bool RouteBook::route(const uint32_t slot, route_t *route) {
    const bool found = file.begin() && file.getRoute(slot, route);
    file.end();

    return found;
}

bool RouteBook::point(const uint32_t slot, route_point_t *point) {
    const bool found = file.begin() && file.getPoint(slot, point);
    file.end();

    return found;
}

bool RouteBook::activeRoute(route_t *route) {
    const bool opened = file.begin();

    for (uint32_t slot = 0; opened && file.findRoute(slot, route); slot = route->slot + 1) {
        if (route->active) {
            file.end();
            return true;
        }
    }

    file.end();
    return false;
}

bool RouteBook::pointWaypoint(const route_point_t &point, waypoint_t *waypoint) {
    return library.findNumber(point.waypoint, waypoint);
}

uint32_t RouteBook::pointsNaming(const uint32_t number) {
    const bool opened = file.begin();
    const uint32_t count = opened ? file.pointsNaming(number) : 0;
    file.end();

    return count;
}


// ************** Changing

bool RouteBook::newRoute(const file_string &name, route_t *route) {
    route->name = name;
    const bool added = file.begin() && file.addRoute(route);
    file.end();

    return added;
}

bool RouteBook::addWaypoint(const uint32_t routeSlot, const uint32_t after, const uint32_t number,
                            route_point_t *point) {
    waypoint_t waypoint;
    const bool present = library.findNumber(number, &waypoint);

    if (!present) {
        LOG_ERROR("ER1612", "Routes: no waypoint WP%lu to add", (unsigned long) number);
        return false;
    }

    const bool inserted = file.begin() && file.insertPoint(routeSlot, after, number, point);
    file.end();

    return inserted;
}

bool RouteBook::addPosition(const uint32_t routeSlot, const uint32_t after, const position_coords &position,
                            const waypoint_provenance_t provenance, route_point_t *point,
                            const waypoint_description_t &description) {
    route_t held;
    const bool found = route(routeSlot, &held);

    if (!found) {
        return false;
    }

    // Named after the route and the place the point takes in it, cut short where it must
    waypoint_t own;
    char ending[12];
    const int endingLength = snprintf(ending, sizeof(ending), "-%lu", (unsigned long) held.count + 1);
    const size_t kept = strnlen(held.name.buffer, FILE_STRING_LENGTH);
    const size_t room = FILE_STRING_LENGTH - (size_t) endingLength;
    memcpy(own.name.buffer, held.name.buffer, kept < room ? kept : room);
    strcat(own.name.buffer, ending);
    own.position = position;
    own.provenance = provenance;
    own.description = description;

    const bool added = library.addRouteOnly(&own);

    if (!added) {
        LOG_ERROR("ER1613", "Routes: no waypoint could be made for a point of route R%lu", (unsigned long) held.number);
        return false;
    }

    const bool inserted = file.begin() && file.insertPoint(routeSlot, after, own.number, point);
    file.end();

    // One no route holds goes again
    if (!inserted) {
        library.remove(own.slot);
    }

    return inserted;
}

bool RouteBook::addPlace(const uint32_t routeSlot, const uint32_t after, const bool origin, route_point_t *point) {
    const position_p place = origin ? places.origin() : places.destination();

    if (place.provenance == NOT_SET) {
        return false;
    }

    return addPosition(routeSlot, after, place.position,
                       place.provenance == CALCULATED ? WAYPOINT_CALCULATED : WAYPOINT_FROM_ORIGIN, point,
                       places.description(origin));
}

// The two ends of the leg from the point in slot from; false if there is no next point, or a waypoint is missing
static bool leg_ends(RouteBook &book, WaypointLibrary &library, const uint32_t from, route_point_t *start,
                     waypoint_t *startWaypoint, waypoint_t *endWaypoint) {
    route_point_t end;

    return book.point(from, start) && start->next != ROUTE_NONE && book.point(start->next, &end) &&
           library.findNumber(start->waypoint, startWaypoint) && library.findNumber(end.waypoint, endWaypoint);
}

bool RouteBook::legWays(const uint32_t from, leg_ways_t *ways) {
    route_point_t start;
    waypoint_t startWaypoint;
    waypoint_t endWaypoint;

    if (!leg_ends(*this, library, from, &start, &startWaypoint, &endWaypoint)) {
        return false;
    }

    ways->greatCircle = geodesic_inverse(startWaypoint.position, endWaypoint.position);
    loxodrome_course_distance(startWaypoint.position, endWaypoint.position, &ways->rhumbCourse, &ways->rhumbDistance);
    return true;
}

bool RouteBook::splitLeg(const uint32_t from, const double longest, uint32_t *parts) {
    route_point_t start;
    waypoint_t startWaypoint;
    waypoint_t endWaypoint;
    *parts = 0;

    if (!leg_ends(*this, library, from, &start, &startWaypoint, &endWaypoint) || !(longest > 0)) {
        return false;
    }

    const geodesic_t geodesic = geodesic_inverse(startWaypoint.position, endWaypoint.position);
    const double wanted = ceil(geodesic.distance / longest);
    const uint32_t legs = wanted < 1 ? 1 : wanted > GREAT_CIRCLE_MOST_PARTS ? GREAT_CIRCLE_MOST_PARTS : (uint32_t) wanted;
    *parts = legs;

    // Each after the one before, in order along the leg, each by its share of the distance: no table of them all
    uint32_t after = from;
    route_point_t added;

    for (uint32_t n = 1; n < legs; n++) {
        const position_coords at = geodesic_point(startWaypoint.position, endWaypoint.position, (double) n / legs);
        const bool inserted = addPosition(start.route, after, at, WAYPOINT_CALCULATED, &added);

        if (!inserted) {
            return false;
        }

        after = added.slot;
    }

    return true;
}

bool RouteBook::stopFollowing() {
    route_t active;
    const bool following = activeRoute(&active);

    if (!following) {
        return true;
    }

    const bool stopped = file.begin() && file.setHeading(active.slot, ROUTE_NONE, false);
    file.end();
    return stopped;
}

// The waypoint of a number deleted, if it lives only for routes and no point names it any more
bool RouteBook::release(const uint32_t number) {
    waypoint_t waypoint;
    const bool present = library.findNumber(number, &waypoint);

    if (!present || !waypoint.routeOnly || pointsNaming(number) > 0) {
        return true;
    }

    LOG_STATUS("Routes: WP%lu %s, no route holds it any more, deleted", (unsigned long) number, waypoint.name.buffer);
    return library.remove(waypoint.slot);
}

bool RouteBook::removePoint(const uint32_t slot) {
    route_point_t held;
    const bool removed = file.begin() && file.getPoint(slot, &held) && file.removePoint(slot);
    file.end();

    return removed && release(held.waypoint);
}

bool RouteBook::removeRoute(const uint32_t slot) {
    route_t held;
    route_point_t point;
    const bool found = route(slot, &held);

    if (!found) {
        return false;
    }

    // Its waypoints' numbers, before the points go: at most as many as it has points, walked no further
    uint32_t *numbers = (uint32_t *) malloc(((size_t) held.count + 1) * sizeof(uint32_t));

    if (numbers == nullptr) {
        LOG_ERROR("ER1614", "Routes: no memory to remove route R%lu", (unsigned long) held.number);
        return false;
    }

    uint32_t count = 0;
    const bool opened = file.begin();

    for (uint32_t at = held.first; opened && at != ROUTE_NONE && count < held.count && file.getPoint(at, &point);
         at = point.next) {
        numbers[count++] = point.waypoint;
    }

    const bool removed = opened && file.removeRoute(slot);
    file.end();

    bool released = true;

    for (uint32_t n = 0; n < count && removed; n++) {
        released = release(numbers[n]) && released;
    }

    free(numbers);
    return removed && released;
}

bool RouteBook::deleteWaypoint(const uint32_t waypointSlot, bool *kept) {
    waypoint_t waypoint;
    *kept = false;
    const bool found = library.get(waypointSlot, &waypoint);

    if (!found) {
        return false;
    }

    const bool held = pointsNaming(waypoint.number) > 0;

    if (!held) {
        return library.remove(waypointSlot);
    }

    LOG_STATUS("Routes: WP%lu %s is in a route, kept for it alone", (unsigned long) waypoint.number,
               waypoint.name.buffer);
    *kept = true;
    return library.makeRouteOnly(waypointSlot);
}


// ************** Following

// The origin set to the point in slot from, the destination to the one after it, and the route heading for that one;
// into leg, its travel left as it is. Filled in place, not returned: the calls below reach deep into the files
void RouteBook::setLeg(const route_t &route, const uint32_t from, route_leg_t &leg) {
    route_point_t point;
    route_point_t next;

    const bool opened = file.begin();
    const bool read = opened && file.getPoint(from, &point) && point.route == route.slot;
    const bool nextRead = read && point.next != ROUTE_NONE && file.getPoint(point.next, &next);
    file.end();

    if (!nextRead) {
        return;
    }

    const bool fromFound = library.findNumber(point.waypoint, &leg.from);
    const bool toFound = library.findNumber(next.waypoint, &leg.to);

    if (!fromFound || !toFound) {
        LOG_ERROR("ER1615", "Routes: route R%lu names WP%lu or WP%lu, which is not there", (unsigned long) route.number,
                  (unsigned long) point.waypoint, (unsigned long) next.waypoint);
        leg.waypointMissing = true;
        return;
    }

    const bool placesSet = places.setOrigin(leg.from.position, PROVIDED, leg.from.provenance) &&
                           places.setDestination(leg.to.position, PROVIDED, leg.to.provenance);
    const bool headed = file.begin() && file.setHeading(route.slot, next.slot, true);
    file.end();

    leg.started = true;
    leg.saved = placesSet && headed && (!leg.travel.travelled || leg.travel.saved);
}

route_leg_t RouteBook::follow(const uint32_t routeSlot, const uint32_t from) {
    route_leg_t leg;
    route_t held;
    const bool found = route(routeSlot, &held);

    if (found) {
        setLeg(held, from, leg);
    }

    return leg;
}

route_leg_t RouteBook::nextLeg() {
    route_leg_t leg;
    route_t active;
    route_point_t heading;

    const bool following = activeRoute(&active) && point(active.heading, &heading);

    if (!following) {
        return leg;
    }

    // As the odometer's travel to destination: the leg onto the odometer, the destination the origin now
    leg.travel = travel_to_destination(places.origin(), places.destination());

    if (!leg.travel.travelled) {
        return leg;
    }

    // The point reached is the origin of the next leg; the last one ends the route
    if (heading.next != ROUTE_NONE) {
        setLeg(active, heading.slot, leg);
        return leg;
    }

    const position_p reached = places.destination();
    const bool moved = places.setOrigin(reached.position, reached.provenance) && places.clearDestination();
    const bool stopped = file.begin() && file.setHeading(active.slot, ROUTE_NONE, false);
    file.end();

    leg.finished = true;
    leg.saved = leg.travel.saved && moved && stopped;
    return leg;
}
