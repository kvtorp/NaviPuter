//
// Waypoint files (info/waypoints.md): the navigator's own, the main file, kept on the card and in the flash, every write
// to both; and later collections made on the PC in the same layout. The code takes a waypoint file by its paths, never
// assuming the main one.
//

#ifndef NAVIPUTER_WAYPOINTS_H
#define NAVIPUTER_WAYPOINTS_H
#include "waypoint_types.h"
#include <file_formats.h>

// The main waypoint file: the navigator's, or the self test's (working_path)
static constexpr working_path_t MAIN_WAYPOINTS = { "/sd/navi/waypoints.bin", "/sd/navi/test/waypoints.bin" };

typedef WaypointsHeaderLayout WaypointsHeader;
typedef WaypointsRecordLayout WaypointRecord;

/*
 * One waypoint file. A deleted waypoint keeps its slot, marked, and the header counts the deleted slots; a waypoint
 * added takes a free slot first. Every change raises the waypoint's version and records the device and boot of it.
 * Each change is written line first, header second, so that a write cut short leaves the header behind its lines,
 * never ahead.
 */
class WaypointFile {
public:
    /*
     * The waypoint file at paths. A main file is the device's own (open_own_file): on the card and in the flash,
     * every write to both. Otherwise the one file at its path, as a copy on one medium alone, for a merge
     */
    explicit WaypointFile(const working_path_t &paths, const bool own = true) : paths(paths), own(own) { }

    // Opens the file in the set of files in use; a file not there is made, empty. False if it cannot be opened, or its
    // header is not sound: the file check sees to that
    bool begin();
    void end();

    // The path on the card of the file in use, its flash copy the same under /flash/
    const char *path() const {
        return working_path(paths);
    }

    uint32_t slotCount() const;
    uint32_t deletedCount() const;

    // The waypoints that are not deleted
    uint32_t count() const {
        return slotCount() - deletedCount();
    }

    // The waypoint in a slot, deleted or not; false if it is not sound or beyond the file
    bool get(uint32_t slot, waypoint_t *waypoint);

    /*
     * Adds a waypoint made here: its name and position, and its provenance, are taken from waypoint; its slot, number,
     * creator, version and last change are given here, and written back into waypoint
     */
    // A place's number given, the place's; else the next in the sequence
    bool add(waypoint_t *waypoint, uint32_t placeNumber = 0);

    // Changes the waypoint in waypoint's slot to waypoint's name, position and provenance: its version raised
    bool change(waypoint_t *waypoint);

    // Marks the waypoint in a slot deleted: its version raised, the slot free for the next waypoint added
    bool remove(uint32_t slot);

    /*
     * For a merge: takes a waypoint from another file as it is, its creator and version kept, into this file. With a
     * slot of this file in waypoint.slot and replace, over that waypoint, its number kept; else into a free slot with
     * the next number. waypoint's slot and number are set to where it went
     */
    bool adopt(waypoint_t *waypoint, bool replace);

    /*
     * Moves waypoints from the end of the file into the deleted slots, each read, given its new slot and saved (law 3),
     * and cuts the file after the last waypoint. Each keeps its number. moved: how many were moved
     */
    bool compact(uint32_t *moved);

private:
    const working_path_t paths;
    const bool own;
    own_file_t file;
    WaypointsHeader header;
    WaypointRecord record;
    bool open = false;

    bool startEmpty();
    bool saveHeader();
    bool saveRecord(const waypoint_t &waypoint);
    bool freeSlot(uint32_t *slot);
    bool cutAfter(uint32_t slots);
};

/*
 * Merges the waypoints of from into into, both open (info/waypoints.md). A merge only adds and updates, never deletes:
 * a waypoint deleted in from changes nothing, and one deleted in into comes back from from. Otherwise the same waypoint,
 * by its creator, takes the higher version, a tie keeping into's. A waypoint new to into is added with the next
 * number, and a name already used there for another gets a suffix, "Home-2". A route-only waypoint is left to its
 * route's merge, which copies it for the route alone (merge_routes). Counted into added and updated. False if
 * it could not be done whole: there was no memory for the table of into's waypoints, or a write failed
 */
bool merge_waypoints(WaypointFile &from, WaypointFile &into, uint32_t *added, uint32_t *updated);

// The waypoint written into a record, its slot placed; and read from one
void waypoint_into_record(const waypoint_t &waypoint, WaypointRecord &record);
void waypoint_from_record(const WaypointRecord &record, waypoint_t *waypoint);

extern WaypointFile mainWaypoints;

#endif //NAVIPUTER_WAYPOINTS_H
