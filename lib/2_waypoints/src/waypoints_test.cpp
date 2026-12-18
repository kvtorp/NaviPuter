#include "waypoints_test.h"
#include "waypoints.h"
#include "location_hash.h"
#include "nearby.h"
#include <self_test.h>
#include <geodesy.h>
#include <fcntl.h>
#include <string.h>
#include <memory>
#include <new>

static constexpr uint64_t OTHER_DEVICE = 0x0000CBA987654321ULL;

static file_string name_of(const char *text) {
    file_string name = {};
    strncpy(name.buffer, text, FILE_STRING_LENGTH);
    return name;
}

static waypoint_t make_waypoint(const char *name, const double latitude, const double longitude) {
    waypoint_t waypoint;
    waypoint.name = name_of(name);
    waypoint.position = position_at_lat_lon(latitude, longitude);
    return waypoint;
}

static off_t file_length(const char *path) {
    const int fd = open(path, O_RDONLY);
    const off_t length = fd >= 0 ? lseek(fd, 0, SEEK_END) : -1;

    if (fd >= 0) {
        close(fd);
    }

    return length;
}

static bool wrap_same(const int a, const int b) {
    uint8_t bufferA[64];
    uint8_t bufferB[64];

    while (true) {
        const ssize_t readA = read(a, bufferA, sizeof(bufferA));
        const ssize_t readB = read(b, bufferB, sizeof(bufferB));

        if (readA != readB || readA < 0) {
            return false;
        }

        if (readA == 0) {
            return true;
        }

        if (memcmp(bufferA, bufferB, readA) != 0) {
            return false;
        }
    }
}

// The card's and the flash's copies the same, byte for byte; with no card, the flash's alone is there
static bool copies_same(const char *cardPath) {
    char flashPath[DATA_PATH_LENGTH];
    const bool named = flash_path_of(cardPath, flashPath, sizeof(flashPath));

    if (!card_mounted()) {
        return named && file_exists(flashPath);
    }

    const int a = named ? open(cardPath, O_RDONLY) : -1;
    const int b = named ? open(flashPath, O_RDONLY) : -1;
    const bool same = a >= 0 && b >= 0 && wrap_same(a, b);

    if (a >= 0) {
        close(a);
    }

    if (b >= 0) {
        close(b);
    }

    return same;
}

static bool named(const waypoint_t &waypoint, const char *name) {
    return strcmp(waypoint.name.buffer, name) == 0;
}

static void wrap_test_waypoints(self_test_t *test, WaypointFile &file) {
    waypoint_t a = make_waypoint("Far Formentor", 39.9575, 3.2128);
    waypoint_t b = make_waypoint("Cabrera", 39.1500, 2.9333);
    waypoint_t c = make_waypoint("Dragonera", 39.5833, 2.3167);

    check_true(test, "waypoints: three added", file.add(&a) && file.add(&b) && file.add(&c));
    check_true(test, "waypoints: in slots 0 to 2, numbered 1 to 3",
               a.slot == 0 && b.slot == 1 && c.slot == 2 && a.number == 1 && b.number == 2 && c.number == 3 &&
               file.count() == 3);

    waypoint_t read = {};
    const bool readBack = file.get(0, &read);
    check_true(test, "waypoints: read back as written, name, position and creator",
               readBack && named(read, "Far Formentor") && read.position.latitude == a.position.latitude &&
               read.position.longitude == a.position.longitude &&
               read.position.location.z == a.position.location.z && same_identity(read.creator, a.creator) &&
               read.version == 1 && !read.deleted);
    check_text(test, "waypoints: its location hash, from its position", read.locationHash.buffer,
               location_hash(a.position.location).buffer);

    // A description, as a copy of a light carries
    c.description = {};
    strncpy(c.description.buffer, "Fl(3)W.15s49m19M E2061.5", WAYPOINTS_DESCRIPTION_LENGTH);
    const bool described = file.change(&c) && file.get(2, &read);
    check_text(test, "waypoints: a description written and read back", described ? read.description.buffer : "",
               "Fl(3)W.15s49m19M E2061.5");

    check_true(test, "waypoints: made by this device, in this boot",
               read.creator.device == current_write_mark().device && read.creator.boot == current_write_mark().boot);
    check_true(test, "waypoints: the copies on the card and in the flash the same", copies_same(file.path()));

    // Changed: its number and creator kept, its version raised
    b.name = name_of("Cabrera anchor");
    b.position = position_at_lat_lon(39.1520, 2.9350);
    const bool changed = file.change(&b) && file.get(1, &read);
    check_true(test, "waypoints: changed, its number and creator kept, its version raised",
               changed && named(read, "Cabrera anchor") && read.number == 2 && read.version == 2 &&
               same_identity(read.creator, b.creator));

    // Deleted: its slot free, and taken by the next one added
    const bool removed = file.remove(0) && file.get(0, &read);
    check_true(test, "waypoints: deleted, marked, its version raised, counted",
               removed && read.deleted && read.version == 2 && file.deletedCount() == 1 && file.count() == 2);

    waypoint_t d = make_waypoint("Sa Calobra", 39.8500, 2.8000);
    check_true(test, "waypoints: the next added takes the free slot, with the next number",
               file.add(&d) && d.slot == 0 && d.number == 4 && file.deletedCount() == 0 && file.slotCount() == 3);

    // Of another device: its creator and version kept, numbered here
    waypoint_t other = make_waypoint("Puerto Soller", 39.7950, 2.6930);
    other.creator = { OTHER_DEVICE, 7, 3 };
    other.version = 5;
    other.provenance = WAYPOINT_MERGED;
    const bool adopted = file.adopt(&other, false) && file.get(other.slot, &read);
    check_true(test, "waypoints: one of another device adopted, its creator and version kept, numbered here",
               adopted && read.slot == 3 && read.number == 5 && read.version == 5 &&
               read.creator.device == OTHER_DEVICE && read.provenance == WAYPOINT_MERGED);

    // Compaction: two deleted, the last two waypoints moved into them, the file cut after the last
    const bool twoRemoved = file.remove(1) && file.remove(0);
    uint32_t moved = 0;
    const bool compacted = twoRemoved && file.compact(&moved);
    check_true(test, "waypoints: compacted, the two at the end moved into the deleted slots",
               compacted && moved == 2 && file.slotCount() == 2 && file.deletedCount() == 0);

    waypoint_t first = {};
    waypoint_t second = {};
    const bool bothRead = file.get(0, &first) && file.get(1, &second);
    check_true(test, "waypoints: after compaction, each in its new slot with its own number",
               bothRead && first.slot == 0 && second.slot == 1 && named(first, "Puerto Soller") && first.number == 5 &&
               named(second, "Dragonera") && second.number == 3);
    check_near(test, "waypoints: the file cut after the last slot", (double) file_length(file.path()),
               (double) (WaypointsHeader::bufferLength + 2 * WaypointRecord::bufferLength), 0, " bytes");
    check_true(test, "waypoints: the copies still the same after compaction", copies_same(file.path()));

    // Opened again: what was written is what is there
    file.end();
    const bool reopened = file.begin();
    check_true(test, "waypoints: opened again, the same count and the next number kept",
               reopened && file.count() == 2 && file.add(&a) && a.number == 6);

    // A place: its own number at the top of the range, the sequence going on as if it were not there
    waypoint_t origin = make_waypoint("ORIGIN", 39.5690, 2.6500);
    waypoint_t after = make_waypoint("Cala Figuera", 39.3330, 3.1700);
    const bool placeAdded = file.add(&origin, WAYPOINT_ORIGIN_NUMBER) && file.add(&after);
    check_true(test, "waypoints: a place numbered as a place, the sequence going on past it",
               placeAdded && origin.number == WAYPOINT_ORIGIN_NUMBER && is_place_number(origin.number) &&
               after.number == 7 && !is_place_number(after.number));

    // A merge from another device's file: its waypoints come, its places do not
    if (!card_mounted()) {
        return;
    }

    static constexpr working_path_t OTHER = { "/sd/navi/test/other_waypoints.bin",
                                              "/sd/navi/test/other_waypoints.bin" };
    WaypointFile otherFile(OTHER, false);
    unlink(working_path(OTHER));
    waypoint_t otherOrigin = make_waypoint("ORIGIN", 41.3800, 2.1800);
    waypoint_t otherHarbour = make_waypoint("Port Vell", 41.3750, 2.1830);
    otherHarbour.creator = { OTHER_DEVICE, 9, 1 };
    otherHarbour.version = 1;
    const bool otherMade = otherFile.begin() && otherFile.add(&otherOrigin, WAYPOINT_ORIGIN_NUMBER) &&
                           otherFile.adopt(&otherHarbour, false);
    otherFile.end();

    const uint32_t countBefore = file.count();
    uint32_t added = 0;
    uint32_t updated = 0;
    const bool merged = otherMade && otherFile.begin() && merge_waypoints(otherFile, file, &added, &updated);
    otherFile.end();
    check_true(test, "waypoints: merged from another device, its waypoint added, its place left out",
               merged && added == 1 && updated == 0 && file.count() == countBefore + 1);
    unlink(working_path(OTHER));
}

// The device's location hash against the values of NaviFication's model, and the hash's alphabet
void test_location_hash(self_test_t *test) {
    int agreed = 0;
    const int count = (int) (sizeof(LOCATION_HASH_TESTS) / sizeof(LOCATION_HASH_TESTS[0]));

    for (const location_hash_test_t &place : LOCATION_HASH_TESTS) {
        const file_string hash = location_hash({ place.x, place.y, place.z });
        const bool same = strcmp(hash.buffer, place.hash) == 0;

        if (!same) {
            test_note(test, "location hash of (%.6f, %.6f, %.6f): %s, the model %s", place.x, place.y, place.z,
                      hash.buffer, place.hash);
        }

        agreed += same ? 1 : 0;
    }

    check_true(test, "location hash: as NaviFication's model, every test place", agreed == count);
    check_text(test, "location hash: none for a position not set", location_hash({ 0, 0, 0 }).buffer, "");
}

void test_waypoints(self_test_t *test) {
    const bool folderMade = use_self_test_files(true);

    if (!check_true(test, "waypoints: the self test's folders", folderMade)) {
        use_self_test_files(false);
        return;
    }

    WaypointFile file = WaypointFile(MAIN_WAYPOINTS);
    unlink_own_file(file.path());

    const bool begun = file.begin();

    if (check_true(test, "waypoints: a new file made, empty", begun && file.slotCount() == 0)) {
        wrap_test_waypoints(test, file);
    }

    file.end();
    unlink_own_file(file.path());
    use_self_test_files(false);
}

/*
 * Nearby, off Tarifa: a place a mile away, one some 15 miles off, one across the ocean, and the far side of the Earth,
 * listed by their distance as the navigator's waypoints are. The mile reaches the longest length and is the one found
 * first; zooming out takes in the others in order of distance. Then a run of a location index: listed at its length,
 * and a run still to read counted where the view is chosen
 */
void test_nearby(self_test_t *test) {
    const position_coords tarifa = position_at_lat_lon(36.0, -5.6);
    const position_coords mile = position_at_lat_lon(36.0, -5.62);
    const position_coords ceuta = position_at_lat_lon(35.9, -5.3);
    const position_coords azores = position_at_lat_lon(38.7, -27.2);
    const position_coords antipode = position_at_lat_lon(-36.0, 174.4);

    // Some 6 KB: from the heap, as the stack of the loop has 8 KB in all
    std::unique_ptr<nearby_t> held(new (std::nothrow) nearby_t());

    if (!check_true(test, "nearby: memory for the test", held != nullptr)) {
        return;
    }

    nearby_t &nearby = *held;

    check_true(test, "nearby: none around a position not set", !nearby_start(&nearby, { 0, 0, 0 }));
    check_true(test, "nearby: started around Tarifa", nearby_start(&nearby, tarifa.location));
    check_true(test, "nearby: nothing given, nothing found",
               nearby_deepest(nearby) == 0 && nearby_fitting(nearby, 6) == 0);

    nearby_add_near(&nearby, NEARBY_COLLECTION, 7, antipode.location);
    nearby_add_near(&nearby, NEARBY_WAYPOINT, 3, ceuta.location);
    nearby_add_near(&nearby, NEARBY_COLLECTION, 5, azores.location);
    nearby_add_near(&nearby, NEARBY_WAYPOINT, 1, mile.location);

    // A mile is within the reach of 13 characters, 1.3 nm, not of 14, 0.66 nm
    const int deepest = nearby_deepest(nearby);
    const nearby_point_t &first = nearby.kept[deepest][0];
    check_true(test, "nearby: the mile found first, alone at the longest length, 13 characters",
               deepest == 13 && nearby.count[deepest] == 1 && first.kind == NEARBY_WAYPOINT && first.slot == 1);
    check_near(test, "nearby: its distance", first.distance / RADIANS_PER_NM, 0.97, 0.05, " nm");

    bool fewer = true;

    for (int level = 2; level < NEARBY_LEVELS; level++) {
        fewer = fewer && nearby.count[level] <= nearby.count[level - 1];
    }

    const nearby_point_t *all = nearby.kept[1];
    check_true(test, "nearby: fewer places at every longer length; the far side of the Earth at none",
               fewer && nearby.count[1] == 3);
    check_true(test, "nearby: a face of the cube's reach, all three in order of distance",
               nearby.keptCount[1] == 3 && all[0].slot == 1 && all[1].slot == 3 && all[2].slot == 5);

    // Opened where the places fit: all three in three rows, two rows a longer length, one row the mile alone
    const int fitTwo = nearby_fitting(nearby, 2);
    check_true(test, "nearby: opened at the widest view that fits",
               nearby_fitting(nearby, 3) == 1 && fitTwo > 1 && nearby.count[fitTwo] == 2 &&
               nearby.count[fitTwo - 1] == 3 && nearby.count[nearby_fitting(nearby, 1)] == 1);

    // A location index's run: listed at its length alone; still to read, counted where the view is chosen
    nearby_keep(&nearby, 9, NEARBY_COLLECTION, 11, ceuta.location);
    nearby.pending[1] = 4;
    nearby.pending[2] = 4;
    check_true(test, "nearby: a run of the location index listed at its length alone",
               nearby.count[9] == 3 && nearby.count[8] == 2 && nearby.kept[9][1].slot == 3);
    check_true(test, "nearby: a run still to read keeps the view wider than it from fitting",
               nearby_fitting(nearby, 3) == 3);
    nearby_add_near(&nearby, NEARBY_COLLECTION, 12, ceuta.location, 10);
    check_true(test, "nearby: a place of the deepest run, listed from the length after it, beyond its reach",
               nearby.count[10] == 1);
    check_near(test, "nearby: a cell of one character, a face of the cube", nearby_cell_nm(1), 5400, 0, " nm");
    check_near(test, "nearby: of the whole hash", nearby_cell_nm(NEARBY_LEVELS - 1), 5400.0 / 32768, 1e-9, " nm");
}
