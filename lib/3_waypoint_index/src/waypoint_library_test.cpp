#include "waypoint_library_test.h"
#include "waypoint_library.h"
#include <self_test.h>
#include <geodesy.h>
#include <string.h>

static waypoint_t make_waypoint(const char *name, const double latitude, const double longitude) {
    waypoint_t waypoint;
    strncpy(waypoint.name.buffer, name, FILE_STRING_LENGTH);
    waypoint.position = position_at_lat_lon(latitude, longitude);
    return waypoint;
}

// What is typed, as the chooser takes it
static lookup_seq typed(const char *text) {
    lookup_seq sequence = {};

    for (size_t n = 0; text[n] != 0 && sequence.length < FILE_STRING_LENGTH; n++) {
        if (Index::isLegalCharacter(text[n])) {
            sequence.buffer[sequence.length++] = Index::getIndexEdge(text[n]);
        }
    }

    return sequence;
}

// Whether typing text finds exactly one waypoint, in slot
static bool finds(WaypointLibrary &library, const char *text, const uint32_t slot) {
    const index_result_t found = library.lookup(typed(text));
    return found.count == 1 && found.results[0] == slot;
}

static bool finds_nothing(WaypointLibrary &library, const char *text) {
    return library.lookup(typed(text)).count == 0;
}

static void wrap_test_library(self_test_t *test, WaypointLibrary &library) {
    waypoint_t formentor = make_waypoint("Far Formentor", 39.9575, 3.2128);
    waypoint_t cabrera = make_waypoint("Cabrera", 39.1500, 2.9333);
    waypoint_t dragonera = make_waypoint("Dragonera", 39.5833, 2.3167);

    check_true(test, "waypoint library: three added", library.add(&formentor) && library.add(&cabrera) &&
               library.add(&dragonera) && library.count() == 3);
    check_true(test, "waypoint library: found by the start of the name, case left aside",
               finds(library, "farf", formentor.slot) && finds(library, "CAB", cabrera.slot));
    check_true(test, "waypoint library: found by its number", finds(library, "wp3", dragonera.slot));

    // The same name again, as the index sees it: made unique
    waypoint_t again = make_waypoint("far formentor", 39.9600, 3.2100);
    check_true(test, "waypoint library: a name in use given a suffix",
               library.add(&again) && strcmp(again.name.buffer, "far formentor-2") == 0 &&
               finds(library, "farformentor-", again.slot));

    waypoint_t blank = make_waypoint("  ", 0, 0);
    check_true(test, "waypoint library: a name with no letter or digit refused", !library.add(&blank));

    // Deleted: found neither by name nor by number
    check_true(test, "waypoint library: deleted, found no more", library.remove(cabrera.slot) &&
               finds_nothing(library, "cabrera") && finds_nothing(library, "wp2") && library.count() == 3);

    // Changed: found by the new name, not the old; its number kept
    dragonera.name = {};
    strncpy(dragonera.name.buffer, "Sa Dragonera", FILE_STRING_LENGTH);
    check_true(test, "waypoint library: renamed, found by the new name, not the old",
               library.change(&dragonera) && finds(library, "sadrag", dragonera.slot) &&
               finds_nothing(library, "dragonera") && finds(library, "wp3", dragonera.slot));

    // Compaction moves the last into the deleted slot: found where it is now
    uint32_t moved = 0;
    const bool compacted = library.compact(&moved);
    waypoint_t moving = {};
    const bool movedRead = library.get(cabrera.slot, &moving);
    check_true(test, "waypoint library: compacted, the one moved found in its new slot",
               compacted && moved == 1 && library.slotCount() == 3 && movedRead &&
               strcmp(moving.name.buffer, "far formentor-2") == 0 && finds(library, "wp4", cabrera.slot) &&
               finds(library, "farformentor-", cabrera.slot));
}

void test_waypoint_library(self_test_t *test) {
    const bool folderMade = use_self_test_files(true);

    if (!check_true(test, "waypoint library: the self test's folders", folderMade)) {
        use_self_test_files(false);
        return;
    }

    WaypointLibrary library;
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));
    library.initialise();

    check_true(test, "waypoint library: new and empty", library.count() == 0 &&
               finds_nothing(library, "a"));
    wrap_test_library(test, library);

    // An index that does not match its file, as after a merge: rebuilt from the file at the next start
    unlink_own_file(working_path(WAYPOINT_INDEX));
    WaypointLibrary restarted;
    restarted.initialise();
    check_true(test, "waypoint library: the index deleted, rebuilt from the file at the start",
               finds(restarted, "sadrag", 2) && finds(restarted, "wp1", 0) && finds_nothing(restarted, "cabrera"));

    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));
    use_self_test_files(false);
}
