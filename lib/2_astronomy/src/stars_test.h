//
// Tests and diagnostics of the astronomy: the almanac, and the files on the card. Test code lives with what it
// tests, see info/layering.md; the screens that run them are in device_ui.h
//

#ifndef NAVIPUTER_STARS_TEST_H
#define NAVIPUTER_STARS_TEST_H

#include <basic_types.h>

// The time of the almanac test, to compare with an outside almanac: 2026-09-13 22:00:00 UTC
constexpr uint16_t ALMANAC_TEST_YEAR = 2026;
constexpr uint8_t ALMANAC_TEST_MONTH = 9;
constexpr uint8_t ALMANAC_TEST_DAY = 13;
constexpr uint8_t ALMANAC_TEST_HOUR = 22;

// The apparent direction of a body at the test time, seen from the earth's centre: ICRS, aberration applied (step
// 9). False if it could not be computed; the direction is then not set
bool test_almanac(uint8_t body, Vector3D *direction);

// The outcome of the file check, a count per verdict. The files the device makes itself may be absent
typedef struct file_check_counts_t {
    int ok = 0;
    int absent = 0;
    int bad = 0;
} file_check_counts_t;

// Checks the header and every line of each file on the card; the details go to Serial
file_check_counts_t check_star_files();

#endif //NAVIPUTER_STARS_TEST_H
