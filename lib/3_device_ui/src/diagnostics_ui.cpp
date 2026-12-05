#include "device_ui.h"
#include <self_test.h>
#include <foundation_test.h>
#include <geodesy_test.h>
#include <stars_test.h>

typedef void (*test_function_t)(self_test_t *test);

// A suite is one line of the summary, and runs up to four test functions
typedef struct suite_t {
    const char *name;
    test_function_t tests[4];
} suite_t;

static const suite_t SUITES[] = {
    { "Maths", { test_foundation, test_geodesy } },
    { "Files", { test_files, test_body_index_rebuild, test_data_copies, test_misplaced_records } },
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
