//
// The route file (info/routes.md): the navigator's routes, several in one file, kept on the card and in the flash,
// every write to both. A route line and a line for each of its points, the points a doubly linked list from the
// route's first to its last. A point names its waypoint by its number; what that means is for the route book
// (route_book.h), which has the waypoints.
//

#ifndef NAVIPUTER_ROUTES_H
#define NAVIPUTER_ROUTES_H
#include <basic_types.h>
#include <records.h>
#include <waypoint_types.h>
#include <file_formats.h>

// A link to nothing: no point before the first, after the last, or to head for
constexpr uint32_t ROUTE_NONE = 0xFFFFFFFF;

// The kind of a line of the route file
typedef enum route_line_kind_t : uint8_t {
    ROUTE_LINE_FREE = 0,
    ROUTE_LINE_ROUTE = 1,
    ROUTE_LINE_POINT = 2
} route_line_kind_t;

typedef struct route_t {
    uint32_t slot = ROUTE_NONE;     // Its line in the file
    uint32_t number = 0;            // Shown as R<number>; given once in its file
    file_string name = {};
    uint32_t first = ROUTE_NONE;    // The slot of its first point
    uint32_t last = ROUTE_NONE;     // The slot of its last point
    uint32_t count = 0;             // Its points
    uint32_t heading = ROUTE_NONE;  // Followed: the slot of the point heading for
    bool active = false;            // Followed; at most one route is
    waypoint_identity_t creator = {};   // The same route on every device
    uint32_t version = 0;           // Raised at every change of it or its points
    write_mark_t changed = {};      // The device and boot of the last change
} route_t;

// What a walk of the lists found (RouteFile::walk)
typedef struct route_walk_t {
    uint32_t routes = 0;
    uint32_t points = 0;            // Reached along the lists
    uint32_t broken = 0;            // Routes whose list does not hold together
    uint32_t loose = 0;             // Points no route's list reaches
    uint32_t freeable = 0;          // Of those, the ones of no broken route: a tidy walk frees them
    uint32_t freed = 0;             // Freed by a tidy walk
    bool freeMiscounted = false;    // The header's count of free slots not the free slots there are
} route_walk_t;

typedef struct route_point_t {
    uint32_t slot = ROUTE_NONE;     // Its line in the file
    uint32_t route = ROUTE_NONE;    // The slot of its route's line
    uint32_t previous = ROUTE_NONE;
    uint32_t next = ROUTE_NONE;
    uint32_t waypoint = 0;          // The waypoint's number in the main waypoint file
} route_point_t;

// The main route file: the navigator's, or the self test's (working_path)
static constexpr working_path_t MAIN_ROUTES = { "/sd/navi/routes.bin", "/sd/navi/test/routes.bin" };

typedef RoutesHeaderLayout RoutesHeader;
typedef RoutesRecordLayout RouteRecord;

/*
 * One route file. A line freed keeps its slot, of the kind free, and the header counts the free slots; a line added
 * takes a free slot first. A change is written so that a write cut short leaves the list as it was or as it is to be,
 * read from its route line forwards: a point inserted is written first, pointing at its neighbours, then the one
 * before it, then the one after, then the route line, then the header that counts it. Every change of a route or its
 * points raises the route's version and records the device and boot of it.
 */
class RouteFile {
public:
    /*
     * The route file at paths. A main file is the device's own (open_own_file): on the card and in the flash, every
     * write to both. Otherwise the one file at its path, as a copy on one medium alone, for a merge or a check
     */
    explicit RouteFile(const working_path_t &paths, const bool own = true) : paths(paths), own(own) { }

    // Opens the file in the set of files in use; a file not there is made, empty. False if it cannot be opened, or its
    // header is not sound
    bool begin();
    void end();

    const char *path() const {
        return working_path(paths);
    }

    uint32_t slotCount() const;

    // The route of a route line; false if the slot holds no route, is not sound, or is beyond the file
    bool getRoute(uint32_t slot, route_t *route);

    // The point of a point line, the same way
    bool getPoint(uint32_t slot, route_point_t *point);

    // The first route at slot from or after it; false if there is none
    bool findRoute(uint32_t from, route_t *route);

    // Adds a route made here, with no points: its name from route; its slot, number, creator and version given here,
    // and written back into route
    bool addRoute(route_t *route);

    /*
     * A point inserted into a route after the point in slot after, or first with ROUTE_NONE, naming the waypoint of
     * that number. point is set to it
     */
    bool insertPoint(uint32_t routeSlot, uint32_t after, uint32_t waypoint, route_point_t *point);

    // A point taken out of its route, its slot freed. A route heading for it heads for the one after; with none, it
    // is no longer followed
    bool removePoint(uint32_t slot);

    // A route and its points, their slots freed
    bool removeRoute(uint32_t slot);

    /*
     * The route followed, heading for the point in slot heading, or not followed with active false. Followed, every
     * other route is not. Not a change of the route: its version stays
     */
    bool setHeading(uint32_t routeSlot, uint32_t heading, bool active);

    // The points that name the waypoint of a number, in any route, but the point in slot except
    uint32_t pointsNaming(uint32_t waypoint, uint32_t except = ROUTE_NONE);

    /*
     * For a merge: a route from another file taken whole, its name, creator, version and last change kept, its points
     * naming the waypoints of the count numbers in waypoints, in order. route->heading is the index among them of the
     * point headed for, or ROUTE_NONE. With replace, over the route in route->slot, its number kept: the new points
     * written first, then the route line, then the old points freed, so that a write cut short leaves the route old or
     * new, and at worst points no list holds. Else into a free slot with the next number. route is set to where it went
     */
    bool adoptRoute(route_t *route, const uint32_t *waypoints, uint32_t count, bool replace);

    /*
     * Every route's list walked: from its first point along the links to its last, each point its route's, linked back
     * to the one before, as many as the route counts, the point headed for among them; then the points no list holds,
     * and the free slots against the header's count. With tidy, the points no route holds freed and the header's count
     * of free slots set right; a point of a route whose list is broken is left, for the navigator to see
     */
    bool walk(route_walk_t *walk, bool tidy);

private:
    const working_path_t paths;
    const bool own;
    own_file_t file;
    RoutesHeader header;
    RouteRecord record;
    bool open = false;

    bool startEmpty();
    bool saveHeader();
    bool readLine(uint32_t slot);
    bool saveRoute(const route_t &route);
    bool savePoint(const route_point_t &point);
    bool saveFree(uint32_t slot);
    bool changeRoute(route_t &route);
    void freeSlot(uint32_t *slot, uint32_t from = 0);
    bool walkRoute(const route_t &route, uint8_t *reached, uint32_t *points);
};

class WaypointFile;

/*
 * Merges the routes of from into into, all four files open (info/routes.md, the user, 2026-12-24), after the waypoints
 * of fromWaypoints were merged into intoWaypoints. A route is the same as one here when it goes through the same places
 * in the same order, whoever made it and whatever it is called: then nothing is done, so that swapping cards never
 * doubles a route. Any other is added, never over one here: its name given a suffix where one here has it, "Passage-2";
 * each of its ordinary waypoints found here by its identity, merged in first; each of its route-only waypoints copied
 * in as a new one, for it alone, as deleting a route deletes those, so they are never shared. A point whose waypoint
 * is in neither is left out, counted into pointsLost. Counted into added and same. False if it could not be done
 * whole: no memory, or a write failed
 */
bool merge_routes(RouteFile &from, RouteFile &into, WaypointFile &fromWaypoints, WaypointFile &intoWaypoints,
                  uint32_t *added, uint32_t *same, uint32_t *pointsLost);

/*
 * The route-only waypoints of waypoints that no point of routes names, any point, in a list or loose: left behind by a
 * change cut short, or brought by a waypoint merge of before (2026-12-24). Their slots into a new array in *slots, for the caller to
 * free, and their count; both files open. False if there was no memory
 */
bool unused_route_only(RouteFile &routes, WaypointFile &waypoints, uint32_t **slots, uint32_t *count);

#endif //NAVIPUTER_ROUTES_H
