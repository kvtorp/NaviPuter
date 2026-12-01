//
// The self test: checks that compare what the device computes with what it should be. Every check prints a line on
// Serial, PASS or FAIL with the values, so that the log can be read back in full; the counts are kept per suite and
// in total, for the summary on the screen. The tests themselves live with the code they test, in *_test.cpp; their
// headers declare them with a forward declaration of self_test_t, so they need not include this one
//

#ifndef NAVIPUTER_SELF_TEST_H
#define NAVIPUTER_SELF_TEST_H

#include <stdint.h>

struct self_test_t {
    const char *suite = "";
    uint32_t suitePassed = 0;
    uint32_t suiteFailed = 0;
    uint32_t passed = 0;
    uint32_t failed = 0;
    unsigned long suiteStarted = 0;
    unsigned long started = 0;
};

/*
 * The log, on Serial:
 *     SELFTEST START built <date> <time>
 *     SELFTEST SUITE <suite>
 *     PASS <suite>: <check>: <values>
 *     FAIL <suite>: <check>: <values>
 *     NOTE <suite>: <text>
 *     SELFTEST SUITE DONE <suite>: <passed> passed, <failed> failed, <ms> ms
 *     SELFTEST DONE <passed> passed, <failed> failed, <ms> ms
 * The calculations under test log as they always do, STATUS and ERmmnn lines in between.
 */
void test_start(self_test_t *test);
void test_suite(self_test_t *test, const char *suite);
void test_suite_done(self_test_t *test);
void test_done(self_test_t *test);

// A line of context, counted as nothing
void test_note(self_test_t *test, const char *format, ...) __attribute__((format(printf, 2, 3)));

// Each returns whether the check passed. The name says what is checked, the unit is printed after the values
bool check_true(self_test_t *test, const char *name, bool condition);
bool check_near(self_test_t *test, const char *name, double actual, double expected, double tolerance,
                const char *unit);
// As check_near, for angles in degrees: the difference is taken the short way round, so 359.9 is near 0
bool check_angle(self_test_t *test, const char *name, double actual, double expected, double tolerance);
// At most the limit, such as an error that should be small; NAN fails
bool check_at_most(self_test_t *test, const char *name, double actual, double limit, const char *unit);
// At least the limit; NAN fails
bool check_at_least(self_test_t *test, const char *name, double actual, double limit, const char *unit);
bool check_text(self_test_t *test, const char *name, const char *actual, const char *expected);

#endif //NAVIPUTER_SELF_TEST_H
