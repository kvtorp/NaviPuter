// The self test on the PC, see tools/pc_selftest.py: the suites of SelfTest, with the same log on standard output.
// Suite names on the command line run only those; the exit code is 1 if a check failed
#include <self_test.h>
#include <foundation_test.h>
#include <geodesy_test.h>
#include <stars_test.h>
#include <magnetic_test.h>
#include <system_store_test.h>
#include <own_files_test.h>
#include <waypoints_test.h>
#include <waypoint_library_test.h>
#include <route_book_test.h>
#include <collections_test.h>
#include <body_index.h>
#include <persistence.h>
#include <system_store.h>
#include <file_check.h>
#include <string.h>

typedef void (*test_function_t)(self_test_t *test);

typedef struct suite_t {
    const char *name;
    test_function_t tests[12];
} suite_t;

// As in diagnostics_ui.cpp
static const suite_t SUITES[] = {
    { "Maths", { test_foundation, test_geodesy, test_location_hash, test_nearby } },
    { "Files", { test_files, test_body_index_rebuild, test_data_copies, test_misplaced_records, test_record_positions,
                test_file_repair, test_system_store,
                test_own_files, test_waypoints, test_waypoint_library, test_routes, test_collections } },
    { "Almanac", { test_almanac, test_eclipses, test_magnetic } },
    { "Horizon", { test_horizon, test_day_almanac, test_twilight_sky, test_lunar_distances } },
    { "Fixes", { test_fixes, test_observation_plan } },
};

static bool chosen(const char *suite, const int argc, char **argv) {
    if (argc < 2) {
        return true;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], suite) == 0) {
            return true;
        }
    }

    return false;
}

int main(int argc, char **argv) {
    // As setup() in main.cpp does, after mounting the card
    set_card_mounted(true);
    system_store_begin();
    reconcile_own_files();
    setup_persistence();
    BodyIndex.initialise();

    self_test_t test;
    test_start(&test);

    for (const suite_t &suite : SUITES) {
        if (!chosen(suite.name, argc, argv)) {
            continue;
        }

        test_suite(&test, suite.name);

        for (const test_function_t function : suite.tests) {
            if (function != nullptr) {
                function(&test);
            }
        }

        test_suite_done(&test);
    }

    test_done(&test);

    return test.failed == 0 ? 0 : 1;
}
