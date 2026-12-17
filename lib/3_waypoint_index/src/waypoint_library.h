//
// The navigator's waypoints: the main waypoint file and its index together, every change made to both
// (info/waypoints.md)
//

#ifndef NAVIPUTER_WAYPOINT_LIBRARY_H
#define NAVIPUTER_WAYPOINT_LIBRARY_H
#include <waypoints.h>
#include <index.h>

// The index of the main waypoint file: on the card, or in the flash without it, the flash keeping a copy of the card's
static constexpr working_path_t WAYPOINT_INDEX = { "/sd/navi/waypoints.idx", "/sd/navi/test/waypoints.idx" };

// The key of a waypoint's number in its index, WP<number>
file_string waypoint_number_key(uint32_t number);

/*
 * The index of a waypoint file: every waypoint not deleted by its name and by WP<number>, each leading to its slot.
 * Built in memory where it fits (Index::rebuild)
 */
class WaypointIndexFile : public Index {
public:
    explicit WaypointIndexFile(WaypointFile &file) : Index(nullptr), file(file) { }

    // At its path for the medium in use; rebuilt from the file, open, where its count of names is not the file's
    void initialise() override;

    // The count of names a complete index holds: the number of each waypoint not deleted, but a place, which is found
    // by its name alone, and its name where it has one the index can hold. The file open
    uint32_t expectedMatches();

    // With the card: the card's copy to the flash, unless the flash holds the same
    bool keepFlashCopy();

    const char *cardPath() const;

protected:
    // Every waypoint not deleted, from the file, open
    bool addAll() override;

private:
    WaypointFile &file;
    char path[DATA_PATH_LENGTH] = {};
    char flashPath[DATA_PATH_LENGTH] = {};
};

class WaypointLibrary {
public:
    WaypointLibrary() : file(MAIN_WAYPOINTS), index(file) { }

    // At startup, after the own files are reconciled, and after the self test: the index opened, rebuilt where it does
    // not match the file, and its copy kept in the flash
    void initialise();

    // The waypoints not deleted, and the slots of the file
    uint32_t count();

    // The index holds as many names as the file gives it: a start finds nothing to rebuild
    bool indexMatches();
    uint32_t slotCount();

    bool get(uint32_t slot, waypoint_t *waypoint);

    /*
     * A name no other waypoint has, as the index sees it, against names and numbers alike: the name, else with -2,
     * -3 ... cut short where it must. False if the name has no letter or digit, and could not be found
     */
    bool uniqueName(file_string *name);

    // Adds a waypoint made here (WaypointFile::add), its name made unique, and puts it in the index
    bool add(waypoint_t *waypoint);

    // The waypoint of a name, as the index sees it, case left aside; false if there is none. A waypoint that lives
    // only for routes has no name here
    bool findName(const file_string &name, waypoint_t *found);

    // The waypoint of a number, WP<number>, route-only ones too; false if there is none, or it is deleted
    bool findNumber(uint32_t number, waypoint_t *found);

    // Adds a waypoint that lives only for routes: its name as given, found by its number alone
    bool addRouteOnly(waypoint_t *waypoint);

    /*
     * The waypoint in a slot made one that lives only for routes: out of the index by its name, kept by its number,
     * for a waypoint deleted while a route holds it (info/routes.md)
     */
    bool makeRouteOnly(uint32_t slot);

    /*
     * A waypoint of a name the places keep (places.h), ORIGIN, FIX<yyyymmdd><hhmm> and the like: changed to the
     * position and provenance where it is there, else added under that name as it is. A name the navigator gives can
     * never be one of the reserved ones
     */
    bool setReserved(const char *name, const position_coords &position, waypoint_provenance_t provenance,
                     const waypoint_description_t &description = {});

    // The waypoint of a reserved name deleted; true if there is none afterwards
    bool removeReserved(const char *name);

    // Changes the waypoint in waypoint's slot, its name made unique, and the index with it
    bool change(waypoint_t *waypoint);

    // Deletes the waypoint in a slot, and takes it out of the index
    bool remove(uint32_t slot);

    // Compacts the file (WaypointFile::compact), and builds the index again: the slots have changed
    bool compact(uint32_t *moved);

    // The slots of the waypoints whose names or numbers begin with what is typed, at most six
    index_result_t lookup(const lookup_seq &typed);

    // What is typed taken on to where the names part (Index::autocomplete)
    void autocomplete(file_string *typed);

private:
    WaypointFile file;
    WaypointIndexFile index;
    bool initialised = false;   // The index has its path: nothing is changed before

    bool indexWaypoint(const waypoint_t &waypoint, bool add);
    bool addAsIs(waypoint_t *waypoint, uint32_t placeNumber = 0);
};

extern WaypointLibrary waypointLibrary;

#endif //NAVIPUTER_WAYPOINT_LIBRARY_H
