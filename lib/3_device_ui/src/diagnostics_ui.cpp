#include "device_ui.h"
#include <self_test.h>
#include <foundation_test.h>
#include <geodesy_test.h>
#include <stars_test.h>
#include <magnetic_test.h>
#include <system_store_test.h>
#include <own_files_test.h>
#include <waypoints_test.h>
#include <collections_test.h>
#include <waypoint_library_test.h>
#include <route_book_test.h>
#include <file_check.h>
#include <records.h>
#include <system_store.h>

typedef void (*test_function_t)(self_test_t *test);

// A suite is one line of the summary, and runs up to fourteen test functions
typedef struct suite_t {
    const char *name;
    test_function_t tests[15];
} suite_t;

static const suite_t SUITES[] = {
    { "Maths", { test_foundation, test_geodesy, test_location_hash, test_nearby } },
    { "Files", { test_files, test_body_index_rebuild, test_data_copies, test_misplaced_records, test_record_positions,
                test_file_repair, test_system_store,
                test_own_files, test_waypoints, test_waypoint_library, test_routes, test_collections,
                test_web_file_check, test_home_network, test_web_logs } },
    { "Almanac", { test_almanac, test_eclipses, test_magnetic, test_deviation_card, test_watch_rate } },
    { "Horizon", { test_horizon, test_day_almanac, test_twilight_sky, test_lunar_distances, test_web_sky } },
    { "Fixes", { test_fixes, test_observation_plan, test_web_plan, test_web_state, test_web_places, test_web_routes, test_web_calculate, test_web_almanac, test_web_twilight, test_results_clear } },
};

static constexpr size_t SUITE_COUNT = sizeof(SUITES) / sizeof(SUITES[0]);

// The summary and the suites fill the six lines of the canvas
static_assert(SUITE_COUNT + 1 <= SCREEN_LINES, "One line per suite, and a heading");

static void show_progress(const size_t suite) {
    screen.clearScreen();
    screen.println("Self test");
    screen.printf("%u of %u: %s\n", (unsigned) (suite + 1), (unsigned) SUITE_COUNT, SUITES[suite].name);
    screen.println("Details in the log");
    screen.update();
}

void SelfTest::enter() {
    self_test_t test;
    uint32_t passed[SUITE_COUNT] = {};
    uint32_t failed[SUITE_COUNT] = {};

    test_start(&test);

    for (size_t s = 0; s < SUITE_COUNT; s++) {
        show_progress(s);
        test_suite(&test, SUITES[s].name);

        for (const test_function_t function : SUITES[s].tests) {
            if (function != nullptr) {
                function(&test);
            }
        }

        test_suite_done(&test);
        passed[s] = test.suitePassed;
        failed[s] = test.suiteFailed;
    }

    test_done(&test);
    record_self_test(test.passed, test.failed);

    screen.clearScreen();

    if (test.failed == 0) {
        screen.printf("Self test: all %lu OK\n", (unsigned long) test.passed);
    } else {
        screen.printf("Self test: %lu FAILED\n", (unsigned long) test.failed);
    }

    // The last line without a newline, which would scroll the heading off
    for (size_t s = 0; s < SUITE_COUNT; s++) {
        const char *end = s + 1 < SUITE_COUNT ? "\n" : "";

        if (failed[s] == 0) {
            screen.printf("%-8s %lu OK%s", SUITES[s].name, (unsigned long) passed[s], end);
        } else {
            screen.printf("%-8s %lu of %lu bad%s", SUITES[s].name, (unsigned long) failed[s],
                                  (unsigned long) (passed[s] + failed[s]), end);
        }
    }

    screen.update();
}


// ************** File check and repair

// What is being checked or repaired, kept for the progress
static const char *workingTitle = "";
static unsigned long workingStarted = 0;
static unsigned long progressShown = 0;
static uint32_t filesStarted = 0;

// The progress drawn at most this often: often enough to be seen moving, not so often as to slow the reading
static constexpr unsigned long PROGRESS_EVERY_MS = 500;

static void show_working(const char *title, const char *doing) {
    workingTitle = title;
    workingStarted = millis();
    progressShown = 0;
    filesStarted = 0;

    screen.clearScreen();
    screen.println(title);
    screen.println(doing);
    screen.println("Details in the log");
    screen.update();
}

/*
 * The file being read through and how far, so that a long check is seen to run (the user, 2026-12-23: a check that
 * takes a while is reassuring, one that seems to hang invites a reset); a new file shown at once, else every half second
 */
static void show_file_progress(const char *file, const uint8_t copy, const uint32_t done, const uint32_t total) {
    const unsigned long now = millis();
    const bool newFile = done == 0;
    filesStarted += newFile ? 1 : 0;

    if (!newFile && now - progressShown < PROGRESS_EVERY_MS) {
        return;
    }

    progressShown = now;
    const unsigned long seconds = (now - workingStarted) / 1000;
    const unsigned percent = total > 0 ? (unsigned) ((uint64_t) done * 100 / total) : 100;
    char where[16];

    if (copy < DATA_SET_SD_COPIES) {
        snprintf(where, sizeof(where), "card %u", (unsigned) copy + 1);
    } else {
        snprintf(where, sizeof(where), "flash");
    }

    screen.clearScreen();
    screen.println(workingTitle);
    screen.printf("%s, %s\n", file, where);
    screen.printf("%lu of %lu\n", (unsigned long) done, (unsigned long) total);
    screen.printf("%u%%, file %lu\n", percent, (unsigned long) filesStarted);
    screen.printf("%lu min %02lu s\n", seconds / 60, seconds % 60);
    screen.print("Details in the log");
    screen.update();
}

// The progress told while a check or repair runs, and no longer
static void listen_to_progress(const bool listening) {
    set_file_progress(listening ? show_file_progress : nullptr);
}

// What a repair did, in six lines; the last without a newline, which would scroll the heading off
static void show_repair(const file_repair_counts_t &counts) {
    screen.clearScreen();
    const int notRepaired = counts.copiesFailed + counts.copiesStillBad + counts.ownCopiesFailed;
    screen.println(notRepaired == 0 ? "Repair: done" : "Repair: NOT ALL");
    screen.printf("Copies %d fixed\n", counts.copiesRepaired);
    screen.printf("Failed %d, bad %d\n", counts.copiesFailed, counts.copiesStillBad);
    screen.printf("Headers %d, index %s\n", counts.headerSetsRepaired,
                          counts.bodyIndexRebuilt > 0 ? "new" : "-");
    screen.printf("Own copies %d fixed, %d not\n", counts.ownCopiesRepaired, counts.ownCopiesFailed);
    // Nothing to repair them from: deleted, what they held lost
    screen.printf("Own files lost %d", counts.ownFilesStartedOver);
    screen.update();
}

void FileCheck::enter() {
    show_working("File check", "Reading the essentials");
    listen_to_progress(true);

    const file_check_counts_t counts = check_files();
    save_system_store();

    if (files_marked()) {
        show_working("File check: damage", "Repairing");
        const file_repair_counts_t repaired = repair_files();
        listen_to_progress(false);
        save_system_store();
        show_repair(repaired);
        return;
    }

    listen_to_progress(false);
    screen.clearScreen();
    screen.println(counts.bad + counts.ownCopiesBad == 0 ? "File check: all OK" : "File check: BAD");
    screen.printf("%d OK, %d absent\n", counts.ok, counts.absent);
    screen.printf("Copies bad %d\n", counts.copiesBad);
    screen.printf("Own files bad %d", counts.userBad + counts.ownCopiesBad);
    screen.update();
}

void BackgroundCheck::enter() {
    show_working("Background check", "Reading the charted");
    listen_to_progress(true);

    const file_check_counts_t counts = check_background_files();
    save_system_store();

    if (files_marked()) {
        show_working("Background: damage", "Repairing");
        const file_repair_counts_t repaired = repair_files();
        listen_to_progress(false);
        save_system_store();
        show_repair(repaired);
        return;
    }

    listen_to_progress(false);
    screen.clearScreen();
    screen.println(counts.bad == 0 ? "Background: all OK" : "Background: BAD");
    screen.printf("%d OK, %d absent\n", counts.ok, counts.absent);
    screen.printf("Copies bad %d", counts.copiesBad);
    screen.update();
}

void FileRepair::enter() {
    if (!files_marked()) {
        screen.clearScreen();
        screen.println("File repair");
        screen.println("Nothing marked");
        screen.print("Run File check first");
        screen.update();
        return;
    }

    show_working("File repair", "Repairing");
    listen_to_progress(true);
    const file_repair_counts_t repaired = repair_files();
    listen_to_progress(false);
    save_system_store();
    show_repair(repaired);
}
