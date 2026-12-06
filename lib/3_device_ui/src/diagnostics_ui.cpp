#include "device_ui.h"
#include <self_test.h>
#include <foundation_test.h>
#include <geodesy_test.h>
#include <stars_test.h>
#include <system_store_test.h>
#include <own_files_test.h>
#include <file_check.h>
#include <records.h>
#include <system_store.h>

typedef void (*test_function_t)(self_test_t *test);

// A suite is one line of the summary, and runs up to seven test functions
typedef struct suite_t {
    const char *name;
    test_function_t tests[7];
} suite_t;

static const suite_t SUITES[] = {
    { "Maths", { test_foundation, test_geodesy } },
    { "Files", { test_files, test_body_index_rebuild, test_data_copies, test_misplaced_records,
                test_file_repair, test_system_store,
                test_own_files } },
    { "Almanac", { test_almanac, nullptr } },
    { "Horizon", { test_horizon, nullptr } },
    { "Fixes", { test_fixes, nullptr } },
};

static constexpr size_t SUITE_COUNT = sizeof(SUITES) / sizeof(SUITES[0]);

// The summary and the suites fill the six lines of the canvas
static_assert(SUITE_COUNT + 1 <= MENU_MAX_ENTRIES, "One line per suite, and a heading");

static void show_progress(const size_t suite) {
    screen.clearScreen();
    screen.canvas->println("Self test");
    screen.canvas->printf("%u of %u: %s\n", (unsigned) (suite + 1), (unsigned) SUITE_COUNT, SUITES[suite].name);
    screen.canvas->println("Details on Serial");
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
        screen.canvas->printf("Self test: all %lu OK\n", (unsigned long) test.passed);
    } else {
        screen.canvas->printf("Self test: %lu FAILED\n", (unsigned long) test.failed);
    }

    // The last line without a newline, which would scroll the heading off
    for (size_t s = 0; s < SUITE_COUNT; s++) {
        const char *end = s + 1 < SUITE_COUNT ? "\n" : "";

        if (failed[s] == 0) {
            screen.canvas->printf("%-8s %lu OK%s", SUITES[s].name, (unsigned long) passed[s], end);
        } else {
            screen.canvas->printf("%-8s %lu of %lu bad%s", SUITES[s].name, (unsigned long) failed[s],
                                  (unsigned long) (passed[s] + failed[s]), end);
        }
    }

    screen.update();
}


// ************** File check and repair

static void show_working(const char *title, const char *doing) {
    screen.clearScreen();
    screen.canvas->println(title);
    screen.canvas->println(doing);
    screen.canvas->println("Details on Serial");
    screen.update();
}

// What a repair did, in six lines; the last without a newline, which would scroll the heading off
static void show_repair(const file_repair_counts_t &counts) {
    screen.clearScreen();
    const int notRepaired = counts.copiesFailed + counts.copiesStillBad + counts.ownCopiesFailed;
    screen.canvas->println(notRepaired == 0 ? "Repair: done" : "Repair: NOT ALL");
    screen.canvas->printf("Copies %d fixed\n", counts.copiesRepaired);
    screen.canvas->printf("Failed %d, bad %d\n", counts.copiesFailed, counts.copiesStillBad);
    screen.canvas->printf("Headers %d, index %s\n", counts.headerSetsRepaired,
                          counts.bodyIndexRebuilt > 0 ? "new" : "-");
    screen.canvas->printf("Own copies %d fixed, %d not\n", counts.ownCopiesRepaired, counts.ownCopiesFailed);
    // Nothing to repair them from: deleted, what they held lost
    screen.canvas->printf("Own files lost %d", counts.ownFilesStartedOver);
    screen.update();
}

void FileCheck::enter() {
    show_working("File check", "Reading every file");

    const file_check_counts_t counts = check_files();
    save_system_store();

    if (files_marked()) {
        show_working("File check: damage", "Repairing");
        const file_repair_counts_t repaired = repair_files();
        save_system_store();
        show_repair(repaired);
        return;
    }

    screen.clearScreen();
    screen.canvas->println(counts.bad + counts.ownCopiesBad == 0 ? "File check: all OK" : "File check: BAD");
    screen.canvas->printf("%d OK, %d absent\n", counts.ok, counts.absent);
    screen.canvas->printf("Copies bad %d\n", counts.copiesBad);
    screen.canvas->printf("Own files bad %d", counts.userBad + counts.ownCopiesBad);
    screen.update();
}

void FileRepair::enter() {
    if (!files_marked()) {
        screen.clearScreen();
        screen.canvas->println("File repair");
        screen.canvas->println("Nothing marked");
        screen.canvas->print("Run File check first");
        screen.update();
        return;
    }

    show_working("File repair", "Repairing");
    const file_repair_counts_t repaired = repair_files();
    save_system_store();
    show_repair(repaired);
}
