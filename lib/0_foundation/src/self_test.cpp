#include "self_test.h"
#include <Arduino.h>
#include <logging.h>
#include <math.h>
#include <stdarg.h>

void test_start(self_test_t *test) {
    *test = self_test_t();
    test->started = millis();

    log_text("SELFTEST START built %s %s\n", __DATE__, __TIME__);
}

void test_suite(self_test_t *test, const char *suite) {
    test->suite = suite;
    test->suitePassed = 0;
    test->suiteFailed = 0;
    test->suiteStarted = millis();

    log_text("SELFTEST SUITE %s\n", suite);
}

void test_suite_done(self_test_t *test) {
    log_text("SELFTEST SUITE DONE %s: %lu passed, %lu failed, %lu ms\n", test->suite,
             (unsigned long) test->suitePassed, (unsigned long) test->suiteFailed,
             millis() - test->suiteStarted);
}

void test_done(self_test_t *test) {
    // The stack this task never reached, the whole test through: the margin the deepest suite left (bytes on the ESP32)
    log_text("SELFTEST STACK %lu bytes never used\n", (unsigned long) uxTaskGetStackHighWaterMark(nullptr));
    log_text("SELFTEST DONE %lu passed, %lu failed, %lu ms\n", (unsigned long) test->passed,
             (unsigned long) test->failed, millis() - test->started);
}

void test_note(self_test_t *test, const char *format, ...) {
    char text[160];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    log_text("NOTE %s: %s\n", test->suite, text);
}

// Counts the outcome and starts its line; the caller finishes the line
static bool count(self_test_t *test, const bool passed, const char *name) {
    test->suitePassed += passed ? 1 : 0;
    test->suiteFailed += passed ? 0 : 1;
    test->passed += passed ? 1 : 0;
    test->failed += passed ? 0 : 1;

    log_text("%s %s: %s", passed ? "PASS" : "FAIL", test->suite, name);
    return passed;
}

bool check_true(self_test_t *test, const char *name, const bool condition) {
    count(test, condition, name);
    log_text("\n");

    return condition;
}

static bool check_difference(self_test_t *test, const char *name, const double actual, const double expected,
                             const double difference, const double tolerance, const char *unit) {
    // A NAN difference fails: the comparison is false
    const bool passed = fabs(difference) <= tolerance;

    count(test, passed, name);
    log_text(": %.12g%s, expected %.12g, off %+.3g, tolerance %.3g\n", actual, unit, expected, difference,
             tolerance);

    return passed;
}

bool check_near(self_test_t *test, const char *name, const double actual, const double expected,
                const double tolerance, const char *unit) {
    return check_difference(test, name, actual, expected, actual - expected, tolerance, unit);
}

bool check_angle(self_test_t *test, const char *name, const double actual, const double expected,
                 const double tolerance) {
    return check_difference(test, name, actual, expected, remainder(actual - expected, 360.0), tolerance, "°");
}

bool check_at_most(self_test_t *test, const char *name, const double actual, const double limit, const char *unit) {
    const bool passed = actual <= limit;

    count(test, passed, name);
    log_text(": %.6g%s, at most %.6g\n", actual, unit, limit);

    return passed;
}

bool check_at_least(self_test_t *test, const char *name, const double actual, const double limit, const char *unit) {
    const bool passed = actual >= limit;

    count(test, passed, name);
    log_text(": %.6g%s, at least %.6g\n", actual, unit, limit);

    return passed;
}

bool check_text(self_test_t *test, const char *name, const char *actual, const char *expected) {
    const bool passed = strcmp(actual, expected) == 0;

    count(test, passed, name);

    if (passed) {
        log_text(": \"%s\"\n", actual);
    } else {
        log_text(": \"%s\", expected \"%s\"\n", actual, expected);
    }

    return passed;
}
