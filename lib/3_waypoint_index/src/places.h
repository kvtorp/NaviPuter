//
// The navigator's places, kept as waypoints of the main file (info/waypoints.md): ORIGIN and DESTINATION, which the
// navigation calculations start from and reach, and FIX, the last fix. They are found and changed as any waypoint is;
// a name the navigator gives is never one of theirs. The persistence record keeps no positions
//

#ifndef NAVIPUTER_PLACES_H
#define NAVIPUTER_PLACES_H
#include <waypoint_types.h>

class WaypointLibrary;

static constexpr const char *ORIGIN_WAYPOINT = "ORIGIN";
static constexpr const char *DESTINATION_WAYPOINT = "DESTINATION";
static constexpr const char *FIX_WAYPOINT = "FIX";

class Places {
public:
    explicit Places(WaypointLibrary &library) : library(library) { }

    /*
     * The origin and destination as the calculations take them: the position, and how it came to be, CALCULATED for a
     * waypoint calculated (a destination from a course and distance, a fix not converged), else PROVIDED; NOT_SET
     * where there is none
     */
    position_p origin();
    position_p destination();

    // The last fix, the same way: CALCULATED where it did not converge
    position_p fix();

    // The origin or destination set: CALCULATED kept as a calculated waypoint, PROVIDED with source, where it came from
    bool setOrigin(const position_coords &position, provenance_option provenance,
                   waypoint_provenance_t source = WAYPOINT_TYPED);
    bool setDestination(const position_coords &position, provenance_option provenance,
                        waypoint_provenance_t source = WAYPOINT_TYPED);

    // The waypoint deleted: none set
    bool clearOrigin();
    bool clearDestination();

    /*
     * A fix with a position: FIX set to it, provided if it converged, else calculated; and, where the fix has a
     * time, FIX<yyyymmdd><hhmm> set the same way, for reference: added, or changed where the same sights are
     * calculated again. The origin is left as it is. True if every one was written
     */
    bool recordFix(const position_coords &position, bool converged, const timepoint_t &time);

private:
    WaypointLibrary &library;

    position_p place(const char *name);
    bool setPlace(const char *name, const position_coords &position, provenance_option provenance,
                  waypoint_provenance_t source);
};

// The navigator's places, in the main waypoint file
extern Places places;

#endif //NAVIPUTER_PLACES_H
