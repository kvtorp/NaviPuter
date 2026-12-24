//
// The navigator's routes with their waypoints (info/routes.md): the route file, its points looked up in the main
// waypoint file by number, the waypoints that live only for routes, and following a route leg by leg, the origin and
// destination set as it goes
//

#ifndef NAVIPUTER_ROUTE_BOOK_H
#define NAVIPUTER_ROUTE_BOOK_H
#include <routes.h>
#include <navigation.h>
#include <geodesy.h>

// A leg split along its great circle: parts of at most the length the navigator asks, this on a bare Enter (the user,
// 2026-12-24: "about 100 nm segments, but adaptable so that all segments are the same length")
constexpr double GREAT_CIRCLE_DEFAULT_PART_NM = 100;
// The shortest part asked for, and the most parts: half the earth's circumference in parts of 50 nm
constexpr double GREAT_CIRCLE_SHORTEST_PART_NM = 10;
constexpr uint32_t GREAT_CIRCLE_MOST_PARTS = 216;

// A leg's two ways: the great circle, the geodesic, with its courses, and the rhumb line's course and distance
typedef struct leg_ways_t {
    geodesic_t greatCircle;
    double rhumbCourse = 0;         // Degrees true
    double rhumbDistance = 0;       // nm
} leg_ways_t;

// Following a route: what became of the origin and destination
typedef struct route_leg_t {
    bool started = false;           // A leg to follow: the origin and destination below are set
    bool finished = false;          // The last point reached: the route no longer followed, the destination cleared
    bool waypointMissing = false;   // A point's waypoint could not be found
    travel_t travel;                // Next leg: the leg travelled onto the odometer
    waypoint_t from = {};
    waypoint_t to = {};
    bool saved = false;
} route_leg_t;

class WaypointLibrary;
class Places;

class RouteBook {
public:
    // The routes of the main route file, their points' waypoints in library, followed by setting places
    RouteBook(WaypointLibrary &library, Places &places) : file(MAIN_ROUTES), library(library), places(places) { }

    // The first route at slot from or after it; false if there is none
    bool findRoute(uint32_t from, route_t *route);

    uint32_t routeCount();

    bool route(uint32_t slot, route_t *route);

    bool point(uint32_t slot, route_point_t *point);

    // The route followed; false if none is
    bool activeRoute(route_t *route);

    // The waypoint a point names, by its number; false if it is not there
    bool pointWaypoint(const route_point_t &point, waypoint_t *waypoint);

    // A new route of that name, with no points; route set to it
    bool newRoute(const file_string &name, route_t *route);

    // The waypoint of a number into a route after the point in slot after, or first with ROUTE_NONE
    bool addWaypoint(uint32_t routeSlot, uint32_t after, uint32_t number, route_point_t *point);

    /*
     * A position into a route after a point, or first with ROUTE_NONE: a waypoint that lives only for routes, named
     * after the route and its place there, "Med-3"
     */
    bool addPosition(uint32_t routeSlot, uint32_t after, const position_coords &position,
                     waypoint_provenance_t provenance, route_point_t *point,
                     const waypoint_description_t &description = {});

    /*
     * The origin or the destination into a route after a point, as a copy: a waypoint that lives only for routes, at
     * its position, with its description, such as a light's, named after the route and its place there, "Med-3".
     * ORIGIN and DESTINATION change as the navigator goes; a route cannot name them. False also if the place is not set
     */
    bool addPlace(uint32_t routeSlot, uint32_t after, bool origin, route_point_t *point);

    // The leg from the point in slot from to the next, both ways; false if there is no next, or a waypoint is missing
    bool legWays(uint32_t from, leg_ways_t *ways);

    /*
     * The leg from the point in slot from to the next split along its great circle into parts of equal length, at
     * most longest nm, and at most GREAT_CIRCLE_MOST_PARTS of them: the points between put in as waypoints for the
     * route alone, calculated, each part then a rhumb line to steer. parts: how many the leg is now, 1 if it was short
     * enough already
     */
    bool splitLeg(uint32_t from, double longest, uint32_t *parts);

    // The route followed no longer followed; true if none is
    bool stopFollowing();

    // A point out of its route; its waypoint, if it lives only for routes and no other point names it, deleted
    bool removePoint(uint32_t slot);

    // A route and its points out, the same way
    bool removeRoute(uint32_t slot);

    // The points of every route that name the waypoint of a number
    uint32_t pointsNaming(uint32_t number);

    /*
     * A waypoint deleted by the navigator: one a route holds is kept for its routes, made one that lives only for them
     * (kept true); any other deleted
     */
    bool deleteWaypoint(uint32_t waypointSlot, bool *kept);

    // A route followed from the point in slot from: the origin set to it, the destination to the one after
    route_leg_t follow(uint32_t routeSlot, uint32_t from);

    /*
     * The leg of the route followed travelled, as the odometer's travel to destination: the leg onto the odometer, the
     * destination the origin now, and the next point the destination. After the last, the route is no longer followed
     */
    route_leg_t nextLeg();

private:
    RouteFile file;
    WaypointLibrary &library;
    Places &places;

    bool release(uint32_t number);
    void setLeg(const route_t &route, uint32_t from, route_leg_t &leg);
};

extern RouteBook routeBook;

#endif //NAVIPUTER_ROUTE_BOOK_H
