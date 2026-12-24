#include "own_files_test.h"
#include "file_check.h"
#include <observation_files.h>
#include <ephemeris_files.h>
#include <result_log.h>
#include <waypoints.h>
#include <routes.h>
#include <waypoint_library.h>
#include <observation_plan.h>
#include <lunar_distance.h>
#include <geodesy.h>
#include <self_test.h>
#include <fcntl.h>
#include <string.h>
#include <math.h>

static const Vector3D TEST_INTERCEPTS[] = {
    { .x = 1, .y = 0, .z = 0 },
    { .x = 0, .y = 1, .z = 0 },
    { .x = 0, .y = 0, .z = 1 },
};

static constexpr uint64_t OTHER_DEVICE = 0x0000CBA987654321ULL;

// A byte in the second observation line of a result log file, so that its line fails its checksum
static constexpr off_t DAMAGED_OBSERVATION_BYTE =
    ArchiveHeader::bufferLength + ResultObservationRecord::bufferLength + 15;

static bool wrap_files_same(const int a, const int b) {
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

static bool files_same(const char *pathA, const char *pathB) {
    const int a = open(pathA, O_RDONLY);
    const int b = open(pathB, O_RDONLY);
    const bool same = a >= 0 && b >= 0 && wrap_files_same(a, b);

    if (a >= 0) {
        close(a);
    }

    if (b >= 0) {
        close(b);
    }

    return same;
}

static bool flip_byte(const char *path, const off_t position) {
    uint8_t byte = 0;
    const int fd = open(path, O_RDWR);

    if (fd < 0) {
        return false;
    }

    const bool read = lseek(fd, position, SEEK_SET) == position && ::read(fd, &byte, 1) == 1;
    byte ^= 0xFF;
    const bool written = read && lseek(fd, position, SEEK_SET) == position && write(fd, &byte, 1) == 1;
    close(fd);

    return written;
}

static off_t file_length(const char *path) {
    const int fd = open(path, O_RDONLY);
    const off_t length = fd >= 0 ? lseek(fd, 0, SEEK_END) : -1;

    if (fd >= 0) {
        close(fd);
    }

    return length;
}

// The flash copy's path of a file on the card
static const char *flash_of(const char *cardPath) {
    static char path[DATA_PATH_LENGTH];
    const bool named = flash_path_of(cardPath, path, sizeof(path));

    return named ? path : "";
}

// The boot of the write mark in a header of size bytes, as the file holds it (MarkedHeader, records.h)
static uint32_t header_boot(const char *path, const size_t size) {
    uint32_t boot = 0;
    const int fd = open(path, O_RDONLY);
    const off_t position = (off_t) size - 6;
    const bool read = fd >= 0 && lseek(fd, position, SEEK_SET) == position &&
                      ::read(fd, &boot, sizeof(boot)) == (ssize_t) sizeof(boot);

    if (fd >= 0) {
        close(fd);
    }

    return read ? boot : 0;
}


// ************** Disposable and low-loss files: one copy

static bool make_intercepts() {
    uint32_t number = 0;
    bool added = interceptList.create();

    for (const Vector3D &intercept : TEST_INTERCEPTS) {
        added = added && interceptList.addIntercept(0, 1, intercept, true, &number);
    }

    interceptList.end();
    return added;
}

// The intercepts written in flash-only mode, left in the flash when the card comes back
static bool make_intercepts_without_card() {
    set_card_mounted(false);
    const bool made = make_intercepts();
    set_card_mounted(true);

    return made;
}

static void test_disposable(self_test_t *test) {
    const char *path = working_path(ASTRO_INTERCEPTS);
    const own_file_info_t *info = own_file(FILE_TYPE_INTERCEPTS);

    check_true(test, "own files: intercepts written with the card, on the card alone",
               make_intercepts() && file_exists(path) && !file_exists(flash_of(path)));

    own_file_t file = open_own_file(path, FILE_TYPE_INTERCEPTS, false);
    check_true(test, "own files: a disposable file opened with the card has no flash copy",
               file.primary >= 0 && file.mirror < 0);
    close_own_file(file);

    check_true(test, "own files: intercepts written without the card, in the flash",
               make_intercepts_without_card() && file_exists(flash_of(path)));
    check_true(test, "own files: the card comes back, the disposable flash copy deleted",
               info != nullptr && reconcile_own_file(*info, path) == OWN_FLASH_DELETED &&
               !file_exists(flash_of(path)));
}

// The observations file made afresh, empty, under a write mark, on the medium in use
static bool make_observations(const write_mark_t &mark, const bool withCard) {
    const write_mark_t was = current_write_mark();

    set_card_mounted(withCard);
    set_write_mark(mark);
    const bool cleared = observationList.clear();
    const uint32_t count = observationList.getObservationCount();
    set_card_mounted(true);
    set_write_mark(was);

    return cleared && count == 0;
}

static void test_low_loss(self_test_t *test) {
    const char *path = working_path(ASTRO_OBSERVATIONS);
    const own_file_info_t *info = own_file(FILE_TYPE_OBSERVATIONS);
    const write_mark_t mark = current_write_mark();
    const size_t headerSize = ObservationsHeader::bufferLength;

    // A voyage without the card: the flash's copy newer
    check_true(test, "own files: observations on the card, and newer ones in the flash without it",
               make_observations(mark, true) && make_observations({ mark.device, mark.boot + 5 }, false) &&
               file_exists(path) && file_exists(flash_of(path)));
    check_true(test, "own files: the card comes back, the flash's newer copy kept apart for the navigator",
               info != nullptr && reconcile_own_file(*info, path) == OWN_TO_CHOOSE && own_choices_pending() == 1);

    own_choice_info_t choice = {};
    check_true(test, "own files: the choice shows the flash's and the card's boots",
               own_choice_describe(0, &choice) && choice.cardUsable && choice.flash.boot == mark.boot + 5 &&
               choice.card.boot == mark.boot);

    own_file_t file = open_own_file(path, FILE_TYPE_OBSERVATIONS, false);
    check_true(test, "own files: until chosen, the card's copy in use, the flash's not written",
               file.primary >= 0 && file.mirror < 0);
    close_own_file(file);

    check_true(test, "own files: the flash's taken onto the card, and gone from the flash",
               resolve_own_choice(0, OWN_TAKE_FLASH) && own_choices_pending() == 0 && !file_exists(flash_of(path)) &&
               header_boot(path, headerSize) == mark.boot + 5);

    // Cleared: gone from both
    const bool newerAgain = make_observations({ mark.device, mark.boot + 9 }, false);
    const bool toChoose = newerAgain && info != nullptr && reconcile_own_file(*info, path) == OWN_TO_CHOOSE;
    check_true(test, "own files: cleared, gone from the card and the flash",
               toChoose && resolve_own_choice(0, OWN_CLEAR) && !file_exists(path) && !file_exists(flash_of(path)));

    // Of another device in the flash: the navigator chooses as well; the card's kept
    const bool other = make_observations(mark, true) && make_observations({ OTHER_DEVICE, mark.boot }, false);
    check_true(test, "own files: a flash copy of another device kept apart for the navigator",
               other && info != nullptr && reconcile_own_file(*info, path) == OWN_TO_CHOOSE);
    check_true(test, "own files: the card's kept, the flash's deleted",
               resolve_own_choice(0, OWN_KEEP_CARD) && file_exists(path) && !file_exists(flash_of(path)) &&
               header_boot(path, headerSize) == mark.boot);

    // Older in the flash: nothing to choose, deleted
    const bool older = make_observations({ mark.device, mark.boot - 1 }, false);
    check_true(test, "own files: an older flash copy deleted, nothing to choose",
               older && info != nullptr && reconcile_own_file(*info, path) == OWN_FLASH_DELETED &&
               !file_exists(flash_of(path)) && own_choices_pending() == 0);

    bring_flash_copies_back();
}

// Writes a file on the card alone: the flash copy removed first
static bool write_card_only(const char *path, const uint8_t *bytes, const size_t size) {
    unlink_own_file(path);
    const int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0666);
    const bool written = fd >= 0 && write(fd, bytes, size) == (ssize_t) size;

    if (fd >= 0) {
        close(fd);
    }

    return written;
}

// An observations file with no usable header, as one from before a change of layout
static void test_unrecoverable(self_test_t *test) {
    static const uint8_t JUNK[ObservationsHeader::bufferLength + 3 * ObservationRecord::bufferLength] = { 0x55, 0xAA };
    const char *path = working_path(ASTRO_OBSERVATIONS);
    int repaired = 0;
    int failed = 0;
    int lost = 0;

    check_true(test, "own files: an observations file of junk written on the card",
               write_card_only(path, JUNK, sizeof(JUNK)));

    test_note(test, "an observations file with no usable header, on purpose: the ER1308 lines are expected");
    check_near(test, "own files: the file check marks the file not usable", check_own_copies(), 1, 0, " files");

    // Started over by its list after the check, before the repair: looked at again, it is not deleted
    const uint32_t count = observationList.getObservationCount();
    check_true(test, "own files: the list starts the file over, empty", count == 0 && file_exists(path));
    check_near(test, "own files: started over, nothing of the old file past the header", (double) file_length(path),
               ObservationsHeader::bufferLength, 0, " bytes");
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "own files: written since the check, not deleted by the repair",
               lost == 0 && failed == 0 && file_exists(path));

    // Left as it is: deleted, counted as lost, not as repaired
    write_card_only(path, JUNK, sizeof(JUNK));
    check_near(test, "own files: junk again, marked again", check_own_copies(), 1, 0, " files");
    repaired = 0;
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "own files: the file with no usable header deleted, counted as lost",
               lost == 1 && repaired == 0 && failed == 0 && !file_exists(path));
    check_near(test, "own files: checked again, nothing marked", check_own_copies(), 0, 0, " files");
}


// ************** The history

// A result with two observations and one intercept, written to the history in use and spread to every other place
static bool log_test_result(const double latitude) {
    ResultLog &history = resultLogs[result_log_history()];
    result_observation_t observation;
    result_intercept_t intercept;
    result_entry_t entry;

    const bool opened = history.begin();

    if (!opened) {
        return false;
    }

    entry.fix.outcome = fix_result_t::CONVERGED;
    entry.fix.position.latitude = latitude;
    entry.firstObservation = history.observations.getCount();
    entry.firstIntercept = history.intercepts.getCount();
    entry.observationCount = 2;
    entry.interceptCount = 1;
    observation.number = 1;
    intercept.location = TEST_INTERCEPTS[0];

    const bool appended = history.observations.append(observation) && history.observations.append(observation) &&
                          history.intercepts.append(intercept) && history.results.append(entry) &&
                          history.commit();
    const bool spread = appended && spread_result(history);
    history.end();

    return spread;
}

// The number of results at a place; 0 if none can be read
static uint32_t results_at(const uint8_t place) {
    ResultLog &log = resultLogs[place];
    const bool present = log.exists();
    const bool opened = present && log.begin();
    const uint32_t count = opened ? log.results.getCount() : 0;

    if (opened) {
        log.end();
    }

    return count;
}

// The path of a result log file at a place
static const char *history_path(const uint8_t place, const char *file) {
    static char path[DATA_PATH_LENGTH];
    const bool named = result_log_path(place, file, path, sizeof(path));

    return named ? path : "";
}

// Every copy of the result log on the card the same as the first, file for file
static bool card_copies_same() {
    static const char *FILES[] = { FILE_NAME_RESULTS, FILE_NAME_RESULT_OBSERVATIONS, FILE_NAME_RESULT_INTERCEPTS };
    char first[DATA_PATH_LENGTH];
    bool same = true;

    for (const char *file : FILES) {
        for (uint8_t place = 1; place < RESULT_LOG_CARD_COPIES; place++) {
            const bool named = result_log_path(0, file, first, sizeof(first));
            same = same && named && files_same(first, history_path(place, file));
        }
    }

    return same;
}

static void test_history(self_test_t *test) {
    int repaired = 0;
    int failed = 0;
    int lost = 0;

    check_true(test, "history: a result logged, on every copy on the card and as the last in the flash",
               log_test_result(10) && results_at(0) == 1 && results_at(RESULT_LOG_CARD_COPIES - 1) == 1 &&
               results_at(RESULT_LOG_LAST) == 1 && !resultLogs[RESULT_LOG_FLASH].exists());
    check_true(test, "history: a second result; the flash still holds the last alone",
               log_test_result(20) && results_at(0) == 2 && results_at(RESULT_LOG_LAST) == 1);
    check_true(test, "history: the copies on the card the same", card_copies_same());

    // A line damaged in one copy, another copy missing: both repaired from the others
    test_note(test, "a result log copy damaged and another deleted, on purpose: the ER1313 lines are expected");
    const bool damaged = flip_byte(history_path(1, FILE_NAME_RESULT_OBSERVATIONS), DAMAGED_OBSERVATION_BYTE);
    const bool deleted = RESULT_LOG_CARD_COPIES > 2 && unlink(history_path(2, FILE_NAME_RESULTS)) == 0;
    check_near(test, "history: the file check finds the damaged copy and the missing one", check_own_copies(),
               damaged && deleted ? 2 : 0, 0, " copies");
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "history: both repaired from the others, the copies the same again",
               repaired == 2 && failed == 0 && lost == 0 && card_copies_same());
    check_near(test, "history: checked again, nothing marked", check_own_copies(), 0, 0, " copies");

    // Without the card: into the flash's history; added to the card's copies when it comes back, once
    set_card_mounted(false);
    const bool loggedWithout = log_test_result(30) && log_test_result(40);
    set_card_mounted(true);
    check_true(test, "history: two results without the card, in the flash's history",
               loggedWithout && results_at(RESULT_LOG_FLASH) == 2 && results_at(0) == 2);

    reconcile_own_files();
    check_true(test, "history: the card comes back, the flash's results added to every copy, the flash's history gone",
               results_at(0) == 4 && results_at(RESULT_LOG_CARD_COPIES - 1) == 4 &&
               !resultLogs[RESULT_LOG_FLASH].exists() && card_copies_same());

    reconcile_own_files();
    check_true(test, "history: the last result in the flash, already the card's last, not added again",
               results_at(0) == 4 && results_at(RESULT_LOG_LAST) == 1);

    ResultLog &last = last_result_log();
    check_true(test, "history: the plot reads the flash's last result", &last == &resultLogs[RESULT_LOG_LAST]);
}

// The lines of the time log at a place; 0 if none can be read
static uint32_t times_at(const uint8_t place) {
    ArchiveFile<TimeRecord> &log = time_log_at(place);
    const bool opened = log.setPlace(place) && file_exists(log.path()) && log.open(false);
    const uint32_t count = opened ? log.getCount() : 0;

    if (opened) {
        log.close();
    }

    return count;
}

static bool remove_time_logs() {
    bool removed = true;

    for (uint8_t place = 0; place < RESULT_LOG_LAST; place++) {
        removed = (!result_log_reachable(place) || remove_time_log(place)) && removed;
    }

    return removed;
}

static bool log_test_time(const uint8_t second) {
    time_entry_t entry;
    entry.body = STAR(9);
    entry.watch.year = 2027;
    entry.watch.month = 1;
    entry.watch.day = 14;
    entry.watch.hour = 19;
    entry.watch.minute = 5;
    entry.watch.second = second;
    entry.measured = 1.25;
    entry.latitude = 41.2;
    entry.longitude = 1.8;
    entry.found = entry.watch;

    return log_time_sight(entry);
}

// The time log: on every copy on the card, never with the last result; repaired as the result log is, and apart from it
static void test_time_log(self_test_t *test) {
    int repaired = 0;
    int failed = 0;
    int lost = 0;
    time_entry_t read;
    ArchiveFile<TimeRecord> &first = time_log_at(0);

    remove_time_logs();
    const bool logged = log_test_time(4) && log_test_time(5);
    const bool opened = logged && first.setPlace(0) && first.open(false);
    const bool got = opened && first.get(1, &read);

    if (opened) {
        first.close();
    }

    check_true(test, "time log: two sights, on every copy on the card, not in the flash",
               logged && times_at(0) == 2 && times_at(RESULT_LOG_CARD_COPIES - 1) == 2 &&
               times_at(RESULT_LOG_FLASH) == 0 && !file_exists(history_path(RESULT_LOG_LAST, FILE_NAME_TIME_LOG)));
    check_true(test, "time log: the second sight read back as written",
               got && read.body == STAR(9) && read.watch.second == 5 && read.measured == 1.25 &&
               read.found.minute == 5 && read.latitude == 41.2);

    test_note(test, "a time log copy damaged, on purpose: the ER1313 line is expected");
    const bool damaged = flip_byte(history_path(1, FILE_NAME_TIME_LOG), ArchiveHeader::bufferLength + 10);
    check_near(test, "time log: the file check finds the damaged copy", check_own_copies(), damaged ? 1 : 0, 0,
               " copies");
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "time log: repaired from the others, the result log untouched",
               repaired == 1 && failed == 0 && lost == 0 && times_at(1) == 2 && results_at(0) == 4 &&
               files_same(history_path(0, FILE_NAME_TIME_LOG), history_path(1, FILE_NAME_TIME_LOG)));

    set_card_mounted(false);
    const bool loggedWithout = log_test_time(6);
    set_card_mounted(true);
    check_true(test, "time log: a sight without the card, in the flash's history",
               loggedWithout && times_at(RESULT_LOG_FLASH) == 1 && times_at(0) == 2);

    reconcile_own_files();
    check_true(test, "time log: the card comes back, the flash's sight added to every copy, the flash's gone",
               times_at(0) == 3 && times_at(RESULT_LOG_CARD_COPIES - 1) == 3 && times_at(RESULT_LOG_FLASH) == 0 &&
               !file_exists(history_path(RESULT_LOG_FLASH, FILE_NAME_TIME_LOG)));
    check_near(test, "time log: checked again, nothing marked", check_own_copies(), 0, 0, " copies");
    remove_time_logs();
}

// Flips a byte of the header's line count, the file type left: a damaged header, not another layout
static bool damage_card_headers() {
    bool damaged = true;

    for (uint8_t place = 0; place < RESULT_LOG_CARD_COPIES; place++) {
        damaged = damaged && flip_byte(history_path(place, FILE_NAME_RESULTS), 2);
    }

    return damaged;
}

// The result log: started over only as a whole, and only for another layout; a damaged header is left to the repair
static void test_result_log_starts_over(self_test_t *test) {
    static const uint8_t OLD[ArchiveHeader::bufferLength + 2 * ResultRecord::bufferLength] = { 15, 0xAA };
    ResultLog &history = resultLogs[0];
    const char *path = history_path(0, FILE_NAME_RESULTS);
    int repaired = 0;
    int failed = 0;
    int lost = 0;

    // A results file of a retired type: the three files start over together, nothing left past the headers
    const bool written = write_card_only(path, OLD, sizeof(OLD));
    check_true(test, "own files: a results file of a retired type", written && history.results.toStartOver());
    test_note(test, "a results file of a retired type, on purpose: the result log starts over");
    const bool begun = history.begin();
    const uint32_t count = history.results.getCount();
    history.end();
    check_true(test, "own files: the result log started over, empty", begun && count == 0);
    check_near(test, "own files: started over, nothing of the old file past the header",
               (double) file_length(history_path(0, FILE_NAME_RESULTS)), ArchiveHeader::bufferLength, 0, " bytes");

    // A header damaged in every copy on the card, its type intact: not started over, refused, left to the file check
    remove_result_logs();
    log_test_result(50);
    const bool damaged = damage_card_headers();
    test_note(test, "a results header damaged in every copy, on purpose: the ER0106, ER0377 and ER1314 lines are "
              "expected");
    check_true(test, "own files: a damaged results header, not to start over",
               damaged && !history.results.toStartOver());
    check_true(test, "own files: a damaged results header, refused", !history.begin());

    // The file check marks the history lost; the repair deletes every copy on the card
    check_true(test, "own files: the history with no usable copy marked", check_own_copies() > 0);
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "own files: the history on the card deleted, counted as lost",
               lost == 1 && failed == 0 && !file_exists(path) && !file_exists(history_path(1, FILE_NAME_RESULTS)));
}


// ************** The high-loss files: the waypoints

// The card's and the flash's copies of a file the same, byte for byte
static bool copies_same(const char *cardPath) {
    return files_same(cardPath, flash_of(cardPath));
}

static waypoint_t test_waypoint(const char *name, const double latitude, const double longitude) {
    waypoint_t waypoint;
    strncpy(waypoint.name.buffer, name, FILE_STRING_LENGTH);
    waypoint.position = position_at_lat_lon(latitude, longitude);
    return waypoint;
}

// The waypoint of a name in the main file, by a look through it; false if there is none, or it is deleted
static bool find_waypoint(WaypointFile &file, const char *name, waypoint_t *found) {
    for (uint32_t slot = 0; slot < file.slotCount(); slot++) {
        const bool read = file.get(slot, found);

        if (read && !found->deleted && strcmp(found->name.buffer, name) == 0) {
            return true;
        }
    }

    return false;
}

// A friend's waypoint file on the card, written by another device: the card's copy alone, the flash's left as it is
static bool write_friends_card(const char *cardPath, const bool withHome) {
    const write_mark_t mark = current_write_mark();
    const working_path_t cardOnly = { cardPath, cardPath };
    WaypointFile card = WaypointFile(cardOnly, false);

    if (file_exists(cardPath)) {
        unlink(cardPath);
    }

    set_write_mark({ OTHER_DEVICE, 3 });
    waypoint_t lighthouse = test_waypoint("Friend's light", 39.0, 2.0);
    lighthouse.creator = { OTHER_DEVICE, 3, 1 };
    lighthouse.version = 1;
    waypoint_t home = test_waypoint("home", 41.0, 2.1);
    home.creator = { OTHER_DEVICE, 3, 2 };
    home.version = 1;

    const bool written = card.begin() && card.adopt(&lighthouse, false) && (!withHome || card.adopt(&home, false));
    card.end();
    set_write_mark(mark);

    return written;
}

static void test_high_loss(self_test_t *test) {
    WaypointFile &file = mainWaypoints;
    const char *path = file.path();
    const own_file_info_t *info = high_loss_file(FILE_TYPE_WAYPOINTS);
    const write_mark_t mark = current_write_mark();
    waypoint_t found;
    int repaired = 0;
    int failed = 0;
    int lost = 0;

    file.end();
    unlink_own_file(path);

    waypoint_t home = test_waypoint("Home", 39.5600, 2.6300);
    waypoint_t reef = test_waypoint("Reef", 39.4000, 2.7000);
    const bool made = file.begin() && file.add(&home) && file.add(&reef);
    file.end();
    check_true(test, "waypoints on both media: two added, the card's and the flash's the same",
               made && copies_same(path) && info != nullptr && reconcile_high_loss_file(*info, path) == OWN_SAME);

    // Without the card: written to the flash alone, which is then the newer
    set_card_mounted(false);
    set_write_mark({ mark.device, mark.boot + 5 });
    waypoint_t buoy = test_waypoint("Buoy", 39.4500, 2.7500);
    const bool flashOnly = file.begin() && file.add(&buoy);
    file.end();
    set_card_mounted(true);
    set_write_mark(mark);
    check_true(test, "waypoints on both media: one added without the card, in the flash alone",
               flashOnly && !copies_same(path));
    check_true(test, "waypoints on both media: the card comes back, the flash's newer copy over the card's",
               info != nullptr && reconcile_high_loss_file(*info, path) == OWN_CARD_REFRESHED && copies_same(path));

    // A friend's card: merged into the flash's, which keeps this device's numbers, and copied back
    const bool friendsCard = write_friends_card(path, true);
    check_true(test, "waypoints on both media: a card of another device merged, and copied back",
               friendsCard && info != nullptr && reconcile_high_loss_file(*info, path) == OWN_MERGED &&
               copies_same(path));

    const bool opened = file.begin();
    waypoint_t ownHome;
    waypoint_t theirHome;
    const bool numbersKept = opened && find_waypoint(file, "Home", &ownHome) && ownHome.number == home.number &&
                             find_waypoint(file, "Buoy", &found) && found.number == buoy.number;
    check_true(test, "waypoints merged: this device's keep their numbers", numbersKept);
    check_true(test, "waypoints merged: the friend's added, the same name as one here given a suffix",
               opened && find_waypoint(file, "Friend's light", &found) && found.creator.device == OTHER_DEVICE &&
               found.provenance == WAYPOINT_MERGED && find_waypoint(file, "home-2", &theirHome) &&
               file.count() == 5);

    // Deleted here, still on the friend's card: it comes back
    const bool removed = opened && find_waypoint(file, "Friend's light", &found) && file.remove(found.slot);
    file.end();
    const bool cardAgain = write_friends_card(path, false);
    const bool mergedAgain = removed && cardAgain && info != nullptr &&
                             reconcile_high_loss_file(*info, path) == OWN_MERGED;
    const bool back = file.begin() && find_waypoint(file, "Friend's light", &found);
    check_true(test, "waypoints merged: one deleted here, still on the other card, comes back",
               mergedAgain && back && file.count() == 5 && file.deletedCount() == 0);
    file.end();

    // A line of the card's copy damaged: found, and repaired from the flash's
    test_note(test, "a line of the card's waypoints damaged on purpose: the ER0106, ER0135 and ER1318 lines are "
              "expected");
    const bool damaged = flip_byte(path, (off_t) (WaypointsHeader::bufferLength + WaypointRecord::bufferLength + 20));
    check_true(test, "waypoints: a line of the card's copy damaged, read from the flash's",
               damaged && file.begin() && file.get(1, &found) && found.number == reef.number);
    file.end();
    check_near(test, "waypoints: the file check finds the damaged copy", check_own_copies(), 1, 0, " copies");
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "waypoints: repaired from the flash's, the copies the same again",
               repaired == 1 && failed == 0 && lost == 0 && copies_same(path));

    unlink_own_file(path);
}


// ************** Routes on both media

// The route of a name, and its points' waypoint numbers from the first; false if there is none, or its list breaks
static bool find_route(RouteFile &file, const char *name, route_t *route, uint32_t *numbers, uint32_t *count) {
    route_point_t point;
    *count = 0;

    for (uint32_t slot = 0; file.findRoute(slot, route); slot = route->slot + 1) {
        if (strcmp(route->name.buffer, name) != 0) {
            continue;
        }

        for (uint32_t at = route->first; at != ROUTE_NONE && *count < 8; at = point.next) {
            const bool read = file.getPoint(at, &point);

            if (!read) {
                return false;
            }

            numbers[(*count)++] = point.waypoint;
        }

        return *count == route->count;
    }

    return false;
}

// The waypoint of a number, not deleted, by a look through the file
static bool waypoint_numbered(WaypointFile &file, const uint32_t number, waypoint_t *found) {
    for (uint32_t slot = 0; slot < file.slotCount(); slot++) {
        if (file.get(slot, found) && !found->deleted && found->number == number) {
            return true;
        }
    }

    return false;
}

static bool numbers_are(const uint32_t *numbers, const uint32_t count, const uint32_t *expected,
                        const uint32_t expectedCount) {
    bool same = count == expectedCount;

    for (uint32_t n = 0; same && n < count; n++) {
        same = numbers[n] == expected[n];
    }

    return same;
}

/*
 * A friend's waypoints and routes on the card, written by another device: two waypoints of theirs, and copies of
 * Home, Reef and the route-only Mid made here, as a card from a spare device would hold them. Their routes: a passage
 * of theirs (Cape, Light, Home, and a waypoint they no longer have); their copy of Local, changed in nothing but its
 * version, through the same places; and a Local of their own, changed since (Home, Mid)
 */
static bool write_friends_routes(const route_t &local) {
    const write_mark_t mark = current_write_mark();
    const char *waypointsPath = working_path(MAIN_WAYPOINTS);
    const char *routesPath = working_path(MAIN_ROUTES);
    const working_path_t waypointsOnly = { waypointsPath, waypointsPath };
    const working_path_t routesOnly = { routesPath, routesPath };
    WaypointFile waypoints = WaypointFile(waypointsOnly, false);
    RouteFile routes = RouteFile(routesOnly, false);
    waypoint_t home;
    waypoint_t reef;
    waypoint_t mid;

    // Home, Reef and Mid as this device has them, to be copied into theirs
    const bool ownRead = mainWaypoints.begin() && mainWaypoints.get(0, &home) && mainWaypoints.get(1, &reef) &&
                         mainWaypoints.get(2, &mid);
    mainWaypoints.end();

    unlink(waypointsPath);
    unlink(routesPath);
    set_write_mark({ OTHER_DEVICE, 3 });

    waypoint_t light = test_waypoint("Light", 39.0, 2.0);
    light.creator = { OTHER_DEVICE, 3, 1 };
    light.version = 1;
    waypoint_t cape = test_waypoint("Cape", 38.8, 1.4);
    cape.creator = { OTHER_DEVICE, 3, 2 };
    cape.version = 1;

    // Theirs numbered Light 1, Cape 2, Home 3, Reef 4, Mid 5
    const bool waypointsWritten = ownRead && waypoints.begin() && waypoints.adopt(&light, false) &&
                                  waypoints.adopt(&cape, false) && waypoints.adopt(&home, false) &&
                                  waypoints.adopt(&reef, false) && waypoints.adopt(&mid, false);
    waypoints.end();

    route_t passage;
    strncpy(passage.name.buffer, "Passage", FILE_STRING_LENGTH);
    passage.creator = { OTHER_DEVICE, 3, 0 };
    passage.version = 4;
    passage.changed = { OTHER_DEVICE, 3 };
    const uint32_t passagePoints[] = { 2, 1, 3, 9 };

    route_t theirLocal = local;
    theirLocal.version = local.version + 1;
    theirLocal.changed = { OTHER_DEVICE, 3 };
    theirLocal.heading = ROUTE_NONE;
    theirLocal.active = false;
    const uint32_t samePoints[] = { 3, 5, 4 };

    route_t changedLocal = theirLocal;
    changedLocal.creator = { OTHER_DEVICE, 3, 7 };
    const uint32_t changedPoints[] = { 3, 5 };

    const bool routesWritten = routes.begin() && routes.adoptRoute(&passage, passagePoints, 4, false) &&
                               routes.adoptRoute(&theirLocal, samePoints, 3, false) &&
                               routes.adoptRoute(&changedLocal, changedPoints, 2, false);
    routes.end();
    set_write_mark(mark);

    return waypointsWritten && routesWritten;
}

// A line of a route file written as given on both media, beside the file's own ways: a fault made on purpose
static bool write_route_line(const uint32_t slot, const route_line_kind_t kind, const uint32_t route,
                             const uint32_t previous, const uint32_t next, const uint32_t waypoint) {
    char flashPath[DATA_PATH_LENGTH];
    const char *cardPath = working_path(MAIN_ROUTES);
    const char *paths[] = { cardPath, flash_path_of(cardPath, flashPath, sizeof(flashPath)) ? flashPath : nullptr };
    bool written = paths[1] != nullptr;

    for (const char *path : paths) {
        const int fd = written ? open_file(path, O_RDWR) : -1;
        RouteRecord record;
        record.reset();
        record.placeAt(slot);
        record.setKind(kind);
        record.setRoute(route);
        record.setPrevious(previous);
        record.setNext(next);
        record.setWaypoint(waypoint);
        record.saveInto(fd);
        written = written && fd >= 0 && record.getState() == RecordState::Synced;

        if (fd >= 0) {
            close(fd);
        }
    }

    return written;
}

static void test_route_lists(self_test_t *test) {
    RouteFile routes = RouteFile(MAIN_ROUTES);
    route_t passage;
    route_t local;
    uint32_t numbers[8];
    uint32_t count = 0;
    route_walk_t walk;
    int repaired = 0;
    int failed = 0;
    int lost = 0;

    const bool walked = routes.begin() && routes.walk(&walk, false);
    routes.end();
    check_true(test, "route lists: walked, three routes, eight points, none broken or loose",
               walked && walk.routes == 3 && walk.points == 8 && walk.broken == 0 && walk.loose == 0 &&
               !walk.freeMiscounted);
    check_near(test, "route lists: the file check finds nothing", check_own_copies(), 0, 0, " files");

    // A route-only waypoint no route names, as a change cut short leaves it: found, and deleted by the file repair
    test_note(test, "a route-only waypoint left without a route on purpose: the ER1325 line is expected");
    waypoint_t spare = test_waypoint("Spare-1", 39.3000, 2.5000);
    spare.routeOnly = true;
    const bool spareAdded = mainWaypoints.begin() && mainWaypoints.add(&spare);
    mainWaypoints.end();
    check_near(test, "route lists: a route-only waypoint no route names found by the file check",
               spareAdded ? check_own_copies() : -1, 1, 0, " files");
    repair_own_copies(&repaired, &failed, &lost);
    waypoint_t spareNow;
    const bool spareRead = mainWaypoints.begin() && mainWaypoints.get(spare.slot, &spareNow);
    mainWaypoints.end();
    check_true(test, "route lists: the file repair deletes it, nothing more to find",
               repaired == 1 && failed == 0 && spareRead && spareNow.deleted && check_own_copies() == 0);
    repaired = 0;

    // Passage's route line freed, as a removal cut short leaves its points: loose, and the free slots miscounted
    test_note(test, "a route line freed on purpose: the ER1323 line is expected");
    const bool found = routes.begin() && find_route(routes, "Passage", &passage, numbers, &count);
    routes.end();
    const bool freed = found && write_route_line(passage.slot, ROUTE_LINE_FREE, 0, ROUTE_NONE, ROUTE_NONE, ROUTE_NONE);
    check_near(test, "route lists: points no route holds found by the file check", freed ? check_own_copies() : -1,
               1, 0, " files");
    repair_own_copies(&repaired, &failed, &lost);
    const bool walkedAgain = routes.begin() && routes.walk(&walk, false);
    routes.end();
    check_true(test, "route lists: the file repair frees them, the free slots counted right",
               repaired == 1 && failed == 0 && walkedAgain && walk.routes == 2 && walk.points == 5 &&
               walk.loose == 0 && !walk.freeMiscounted);

    // Local's second point linked back to nothing: the list broken, reported, its points left for the navigator
    test_note(test, "a route's link broken on purpose: the ER1620 and ER1322 lines are expected");
    route_point_t second;
    const bool localFound = routes.begin() && find_route(routes, "Local", &local, numbers, &count) &&
                            routes.getPoint(local.last, &second);
    routes.end();
    const bool broken = localFound && write_route_line(second.slot, ROUTE_LINE_POINT, second.route, ROUTE_NONE,
                                                       second.next, second.waypoint);
    check_near(test, "route lists: a broken list found by the file check", broken ? check_own_copies() : -1, 1, 0,
               " files");
    repaired = 0;
    repair_own_copies(&repaired, &failed, &lost);
    const bool walkedBroken = routes.begin() && routes.walk(&walk, false);
    check_true(test, "route lists: a broken list left as it is by the file repair, its point not freed",
               repaired == 0 && walkedBroken && walk.broken == 1 && walk.loose == 1 && walk.freeable == 0);

    // Deleted by the navigator: nothing left behind
    const bool removed = routes.removeRoute(local.slot) && routes.walk(&walk, false);
    routes.end();
    check_true(test, "route lists: the broken route deleted, nothing loose",
               removed && walk.routes == 1 && walk.loose == 0 && !walk.freeMiscounted);
}

static void test_routes_merged(self_test_t *test) {
    const char *waypointsPath = working_path(MAIN_WAYPOINTS);
    const char *routesPath = working_path(MAIN_ROUTES);
    const own_file_info_t *waypointsInfo = high_loss_file(FILE_TYPE_WAYPOINTS);
    const own_file_info_t *routesInfo = high_loss_file(FILE_TYPE_ROUTES);
    RouteFile routes = RouteFile(MAIN_ROUTES);
    route_t local;
    route_t found;
    route_point_t first;
    route_point_t heading;
    uint32_t numbers[8];
    uint32_t count = 0;

    mainWaypoints.end();
    unlink_own_file(waypointsPath);
    unlink_own_file(routesPath);

    // Here: Home WP1, Reef WP2, Mid WP3 that lives only for routes, and the route Local through Home, Mid and Reef,
    // followed, heading for Home
    waypoint_t home = test_waypoint("Home", 39.5600, 2.6300);
    waypoint_t reef = test_waypoint("Reef", 39.4000, 2.7000);
    waypoint_t mid = test_waypoint("Local-2", 39.4800, 2.6600);
    mid.routeOnly = true;
    const bool waypointsMade = mainWaypoints.begin() && mainWaypoints.add(&home) && mainWaypoints.add(&reef) &&
                               mainWaypoints.add(&mid);
    mainWaypoints.end();
    strncpy(local.name.buffer, "Local", FILE_STRING_LENGTH);
    route_point_t second;
    route_point_t third;
    const bool routeMade = waypointsMade && routes.begin() && routes.addRoute(&local) &&
                           routes.insertPoint(local.slot, ROUTE_NONE, home.number, &first) &&
                           routes.insertPoint(local.slot, first.slot, mid.number, &second) &&
                           routes.insertPoint(local.slot, second.slot, reef.number, &third) &&
                           routes.setHeading(local.slot, first.slot, true) && routes.getRoute(local.slot, &local);
    routes.end();

    // A friend's card: the waypoints merged, then the routes by them, both copied back
    test_note(test, "a friend's route names a waypoint they no longer have: the ER1622 and ER1320 lines are "
              "expected");
    const bool friendsCard = routeMade && write_friends_routes(local);
    check_true(test, "routes on both media: a card of another device merged with its waypoints, and copied back",
               friendsCard && waypointsInfo != nullptr && routesInfo != nullptr &&
               reconcile_high_loss_file(*waypointsInfo, waypointsPath) == OWN_MERGED &&
               copies_same(waypointsPath) && copies_same(routesPath) &&
               reconcile_high_loss_file(*routesInfo, routesPath) == OWN_SAME);

    // Light and Cape added here as WP4 and WP5; Home theirs as WP3, here WP1. Mid, route-only, not merged as a waypoint
    const uint32_t passageHere[] = { 5, 4, 1 };
    const bool passageFound = routes.begin() && find_route(routes, "Passage", &found, numbers, &count);
    check_true(test, "routes merged: the friend's added, each point's waypoint by its number here, the one missing "
               "left out", passageFound && numbers_are(numbers, count, passageHere, 3) && found.version == 4 &&
               found.creator.device == OTHER_DEVICE && !found.active);

    const uint32_t localHere[] = { 1, 3, 2 };
    const bool localFound = find_route(routes, "Local", &found, numbers, &count) &&
                            routes.getPoint(found.heading, &heading);
    check_true(test, "routes merged: their copy going the same way as Local is Local: nothing changed, still followed",
               localFound && numbers_are(numbers, count, localHere, 3) && found.version == local.version &&
               found.slot == local.slot && found.active && heading.waypoint == home.number);

    // Their own Local, changed: beside ours as Local-2, through Home and a copy of Mid of its own, WP6
    const uint32_t changedHere[] = { 1, 6 };
    const bool changedFound = find_route(routes, "Local-2", &found, numbers, &count);
    routes.end();
    check_true(test, "routes merged: a route going another way added beside, renamed Local-2, not followed",
               changedFound && numbers_are(numbers, count, changedHere, 2) && !found.active);

    waypoint_t midNow;
    waypoint_t copy;
    const bool waypointsRead = mainWaypoints.begin() && mainWaypoints.get(mid.slot, &midNow) &&
                               waypoint_numbered(mainWaypoints, 6, &copy);
    mainWaypoints.end();
    check_true(test, "routes merged: the route-only Mid kept for Local, and copied for Local-2, a waypoint of its own",
               waypointsRead && !midNow.deleted && copy.routeOnly && !same_identity(copy.creator, mid.creator) &&
               fabs(copy.position.latitude - mid.position.latitude) < 1e-12 && copies_same(waypointsPath));

    // The same card again: nothing new, not a route nor a waypoint
    uint32_t waypointsBefore = 0;
    const bool countedBefore = mainWaypoints.begin();
    waypointsBefore = countedBefore ? mainWaypoints.slotCount() : 0;
    mainWaypoints.end();
    const bool cardAgain = write_friends_routes(local);
    const bool mergedAgain = cardAgain && reconcile_high_loss_file(*waypointsInfo, waypointsPath) == OWN_MERGED;
    uint32_t routeCount = 0;
    const bool reopened = routes.begin();

    for (uint32_t slot = 0; reopened && routes.findRoute(slot, &found); slot = found.slot + 1) {
        routeCount++;
    }

    const bool sameAgain = find_route(routes, "Local", &found, numbers, &count) &&
                           numbers_are(numbers, count, localHere, 3);
    routes.end();
    const bool countedAfter = mainWaypoints.begin();
    const uint32_t waypointsAfter = countedAfter ? mainWaypoints.slotCount() : 0;
    mainWaypoints.end();
    check_true(test, "routes merged: the same card again adds nothing, the routes not doubled",
               mergedAgain && routeCount == 3 && sameAgain && waypointsAfter == waypointsBefore);

    test_route_lists(test);

    // No route file at all: every route-only waypoint unused, deleted by the file repair; no route file made
    test_note(test, "a route-only waypoint left with no route file on purpose: the ER1325 line is expected");
    unlink_own_file(routesPath);
    waypoint_t lone = test_waypoint("Lone-1", 39.2000, 2.4000);
    lone.routeOnly = true;
    const bool loneAdded = mainWaypoints.begin() && mainWaypoints.add(&lone);
    mainWaypoints.end();
    check_near(test, "route lists: no route file, a route-only waypoint found by the file check",
               loneAdded ? check_own_copies() : -1, 1, 0, " files");
    int repaired = 0;
    int failed = 0;
    int lost = 0;
    repair_own_copies(&repaired, &failed, &lost);
    waypoint_t loneNow;
    const bool loneRead = mainWaypoints.begin() && mainWaypoints.get(lone.slot, &loneNow);
    mainWaypoints.end();
    check_true(test, "route lists: no route file, the route-only waypoint deleted by the file repair, no route file "
               "made", repaired == 1 && failed == 0 && loneRead && loneNow.deleted && !own_file_exists(routesPath));

    unlink_own_file(waypointsPath);
    unlink_own_file(routesPath);
}


// ************** Flash-only mode

static void test_flash_only(self_test_t *test) {
    const copy_health_t cardBefore = file_copy_health(data_file_slot(FILE_TYPE_STAR_CATALOGUE), 0);

    set_card_mounted(false);
    const file_string name = starNames.getName(STAR(0));
    const file_check_counts_t counts = check_data_files();
    set_card_mounted(true);

    const copy_health_t &cardAfter = file_copy_health(data_file_slot(FILE_TYPE_STAR_CATALOGUE), 0);
    check_true(test, "flash-only mode: a star read by its name, from the flash's copy", strcmp(name.buffer, "?") != 0);
    check_true(test, "flash-only mode: the card's copy not tried, not marked",
               cardAfter.firstReadsFailed == cardBefore.firstReadsFailed && cardAfter.damaged == cardBefore.damaged);
    check_near(test, "flash-only mode: the file check finds no copy bad, the card's not looked at", counts.copiesBad,
               0, 0, " copies");
}

// The self test's own files, on both media, left by earlier runs, as one cut short by a crash: the file check counts
// every bad copy
static bool clear_test_own_files() {
    const bool observations = observationList.clear();
    const bool intercepts = interceptList.clear();
    const bool fixes = fixList.clear();
    const bool results = remove_result_logs();
    const bool times = remove_time_logs();

    mainWaypoints.end();
    unlink_own_file(working_path(MAIN_ROUTES));
    unlink_own_file(working_path(MAIN_WAYPOINTS));
    unlink_own_file(working_path(WAYPOINT_INDEX));
    unlink_own_file(working_path(LUNAR_PLAN));
    unlink_own_file(working_path(OBSERVATION_PLAN));

    const bool gone = !own_file_exists(working_path(MAIN_ROUTES)) && !own_file_exists(working_path(MAIN_WAYPOINTS)) &&
                      !own_file_exists(working_path(LUNAR_PLAN));

    return observations && intercepts && fixes && results && times && gone;
}

void test_own_files(self_test_t *test) {
    const bool folderMade = use_self_test_files(true);

    if (!check_true(test, "own files: the self test's folders on the card and in the flash", folderMade)) {
        use_self_test_files(false);
        return;
    }

    check_true(test, "own files: the self test's own files from earlier runs removed", clear_test_own_files());

    test_disposable(test);
    interceptList.clear();
    test_low_loss(test);
    test_unrecoverable(test);
    test_history(test);
    test_time_log(test);
    test_result_log_starts_over(test);
    clear_test_own_files();
    test_high_loss(test);
    test_routes_merged(test);
    use_self_test_files(false);

    test_flash_only(test);
}
