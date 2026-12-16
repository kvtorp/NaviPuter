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
    explicit RouteFile(const working_path_t &paths) : paths(paths) { }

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

private:
    const working_path_t paths;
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
    void freeSlot(uint32_t *slot);
};

#endif //NAVIPUTER_ROUTES_H
