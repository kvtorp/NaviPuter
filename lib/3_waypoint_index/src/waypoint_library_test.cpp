#include "waypoint_library_test.h"
#include "waypoint_library.h"
#include "places.h"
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

    // Nothing typed: each waypoint once, though its name and its number both lead to it
    const index_result_t all = library.lookup(typed(""));
    bool once = all.count == 3;

    for (int a = 0; a < all.count; a++) {
        for (int b = a + 1; b < all.count; b++) {
            once = once && all.results[a] != all.results[b];
        }
    }

    check_true(test, "waypoint library: nothing typed, each waypoint shown once", once);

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

// Origin, destination and the fix as waypoints of the library's file
static void test_places(self_test_t *test, WaypointLibrary &library) {
    Places testPlaces = Places(library);
    const position_coords harbour = position_at_lat_lon(39.5600, 2.6300);
    const position_coords island = position_at_lat_lon(39.1500, 2.9333);
    const position_coords fix = position_at_lat_lon(39.3000, 2.8000);
    waypoint_t found;

    check_true(test, "places: no origin and no destination at first",
               testPlaces.origin().provenance == NOT_SET && testPlaces.destination().provenance == NOT_SET);

    const bool originSet = testPlaces.setOrigin(harbour, PROVIDED);
    const position_p origin = testPlaces.origin();
    check_true(test, "places: the origin set, read back as provided, the same position",
               originSet && origin.provenance == PROVIDED && origin.position.latitude == harbour.latitude &&
               origin.position.location.x == harbour.location.x);
    check_true(test, "places: the origin found as a waypoint, ORIGIN", finds(library, "origin", 0) || 
               library.lookup(typed("origin")).count > 0);

    file_string originName = {};
    strncpy(originName.buffer, "ORIGIN", FILE_STRING_LENGTH);
    const bool originFound = library.findName(originName, &found);
    check_true(test, "places: ORIGIN numbered as a place, and not found by that number",
               originFound && found.number == WAYPOINT_ORIGIN_NUMBER &&
               library.lookup(typed("wp4294967294")).count == 0);

    waypoint_t named = make_waypoint("Origin", 1, 1);
    check_true(test, "places: a waypoint the navigator names Origin made unique, not the place",
               library.add(&named) && strcmp(named.name.buffer, "Origin-2") == 0 &&
               testPlaces.origin().position.latitude == harbour.latitude);

    const bool destinationSet = testPlaces.setDestination(island, CALCULATED);
    check_true(test, "places: a destination calculated, read back as calculated",
               destinationSet && testPlaces.destination().provenance == CALCULATED);

    // A fix: FIX and ORIGIN, and one of its time for reference
    timepoint_t time;
    time.year = 2030;
    time.month = 2;
    time.day = 20;
    time.hour = 22;
    time.minute = 5;
    const bool recorded = testPlaces.recordFix(fix, true, time);
    file_string fixName = {};
    strncpy(fixName.buffer, "FIX", FILE_STRING_LENGTH);
    file_string datedName = {};
    strncpy(datedName.buffer, "FIX203002202205", FILE_STRING_LENGTH);
    check_true(test, "places: a fix leaves the origin as it was",
               recorded && testPlaces.origin().provenance == PROVIDED &&
               testPlaces.origin().position.latitude == harbour.latitude);
    check_true(test, "places: a fix sets FIX, and adds FIX203002202205",
               library.findName(fixName, &found) && found.position.latitude == fix.latitude &&
               found.provenance == WAYPOINT_FROM_FIX && library.findName(datedName, &found));

    // The same sights calculated again: the same time, its waypoint changed rather than another added
    const uint32_t waypointsBefore = library.count();
    const position_coords again = position_at_lat_lon(39.3100, 2.8100);
    const bool recordedAgain = testPlaces.recordFix(again, false, time);
    check_true(test, "places: the same fix again changes FIX203002202205, adds no other",
               recordedAgain && library.count() == waypointsBefore && library.findName(datedName, &found) &&
               found.position.latitude == again.latitude && found.provenance == WAYPOINT_CALCULATED);

    // From last fix: the origin set to FIX, as it is, calculated where it did not converge
    const position_p lastFix = testPlaces.fix();
    const bool originFromFix = testPlaces.setOrigin(lastFix.position, lastFix.provenance, WAYPOINT_FROM_FIX);
    check_true(test, "places: the origin set from the last fix, calculated as the fix",
               originFromFix && lastFix.provenance == CALCULATED && testPlaces.origin().provenance == CALCULATED &&
               testPlaces.origin().position.latitude == again.latitude);

    check_true(test, "places: the destination cleared, none",
               testPlaces.clearDestination() && testPlaces.destination().provenance == NOT_SET);

    // Set again into the slot it freed: found, and the origin as it was
    const bool destinationAgain = testPlaces.setDestination(island, PROVIDED);
    check_true(test, "places: the destination set again after a clear, found where it was put",
               destinationAgain && testPlaces.destination().provenance == PROVIDED &&
               testPlaces.destination().position.latitude == island.latitude);
    check_true(test, "places: the destination set again leaves the origin as it was",
               testPlaces.origin().position.latitude == again.latitude);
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

    test_places(test, restarted);

    // The places after a start, the index as the start leaves it: rebuilt only if it does not match the file
    check_true(test, "places: the index holds every name and number the file gives it, nothing to rebuild at a start",
               restarted.indexMatches());

    WaypointLibrary booted;
    booted.initialise();
    Places bootedPlaces = Places(booted);
    check_true(test, "places: after a start, the destination where it was set, the origin where it was",
               bootedPlaces.destination().provenance == PROVIDED &&
               fabs(bootedPlaces.destination().position.latitude - 39.15) < 1e-9 &&
               bootedPlaces.origin().provenance == CALCULATED &&
               fabs(bootedPlaces.origin().position.latitude - 39.31) < 1e-9);

    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));
    use_self_test_files(false);
}
