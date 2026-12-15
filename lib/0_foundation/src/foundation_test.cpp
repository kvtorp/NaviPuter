#include "foundation_test.h"
#include "self_test.h"
#include "angles.h"
#include "vector.h"
#include "calendar.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// The angle between two directions, radians: atan2 keeps its precision at small angles
static double angle_between(const Vector3D &a, const Vector3D &b) {
    return atan2(norm(cross(a, b)), dot(a, b));
}

static void test_angle_text(self_test_t *test) {
    struct {
        double degrees;
        const char *text;
    } constexpr DMS[] = {
        { -8.2016388888889, "-8° 12' 05.90\"" },
        { 10.999999999, "11° 00' 00.00\"" },    // The rounding carries into the minutes and the degrees
        { 0, "0° 00' 00.00\"" },
        { -0.000000001, "0° 00' 00.00\"" },      // Rounded to zero: no minus sign
        { 179.99583333333, "179° 59' 45.00\"" },
        { NAN, "undefined" },
    };

    char text[32];
    char name[48];

    for (const auto &dms : DMS) {
        format_dms(text, sizeof(text), dms.degrees);
        snprintf(name, sizeof(name), "format_dms(%.11g)", dms.degrees);
        check_text(test, name, text, dms.text);
    }

    struct {
        double hours;
        const char *text;
    } constexpr HMS[] = {
        { 5.2423, "5h 14m 32.28s" },
        { 23.99999999, "24h 00m 00.00s" },
        { NAN, "undefined" },
    };

    for (const auto &hms : HMS) {
        format_hms(text, sizeof(text), hms.hours);
        snprintf(name, sizeof(name), "format_hms(%.11g)", hms.hours);
        check_text(test, name, text, hms.text);
    }

    struct {
        double degrees;
        const char *dm;
        const char *bearing;
    } constexpr DM[] = {
        { -8.2016388888889, "-8°12.1'", "351.8°" },
        { 23.4375, "23°26.3'", "023.4°" },        // A half tenth rounds up
        { 10.99999, "11°00.0'", "011.0°" },       // The rounding carries into the minutes and the degrees
        { -0.0001, "0°00.0'", "000.0°" },         // Rounded to zero: no minus sign
        { 359.96, "359°57.6'", "000.0°" },        // Rounded before it is wrapped
        { 405, "405°00.0'", "045.0°" },
        { NAN, "undefined", "undefined" },
    };

    for (const auto &dm : DM) {
        format_dm(text, sizeof(text), dm.degrees);
        snprintf(name, sizeof(name), "format_dm(%.11g)", dm.degrees);
        check_text(test, name, text, dm.dm);
        format_bearing(text, sizeof(text), dm.degrees);
        snprintf(name, sizeof(name), "format_bearing(%.11g)", dm.degrees);
        check_text(test, name, text, dm.bearing);
    }

    format_hm(text, sizeof(text), 5.2423);
    check_text(test, "format_hm(5.2423)", text, "5h 14.5m");
}

static void test_right_ascension_declination(self_test_t *test) {
    struct {
        const char *name;
        Vector3D direction;
        double hours;
        double degrees;
    } const CASES[] = {
        { "x axis", { 1, 0, 0 }, 0, 0 },
        { "y axis", { 0, 1, 0 }, 6, 0 },
        { "minus x axis", { -1, 0, 0 }, 12, 0 },
        { "minus y axis", { 0, -1, 0 }, 18, 0 },
        { "pole, not unit length", { 0, 0, 2 }, 0, 90 },
        { "3h, 45 degrees", { 1, 1, sqrt(2.0) }, 3, 45 },
    };

    char name[64];

    for (const auto &c : CASES) {
        double hours = 0;
        double degrees = 0;
        right_ascension_declination(c.direction, &hours, &degrees);

        snprintf(name, sizeof(name), "right ascension of the %s", c.name);
        check_near(test, name, hours, c.hours, 1e-12, " h");
        snprintf(name, sizeof(name), "declination of the %s", c.name);
        check_near(test, name, degrees, c.degrees, 1e-12, "°");
    }

    check_near(test, "deg2rad(180)", deg2rad(180), M_PI, 1e-15, " rad");
    check_near(test, "rad2deg(pi / 2)", rad2deg(M_PI / 2), 90, 1e-13, "°");
}

static void test_vectors(self_test_t *test) {
    const Vector3D x = { 1, 0, 0 };
    const Vector3D y = { 0, 1, 0 };
    const Vector3D z = { 0, 0, 1 };

    check_near(test, "dot((1, 2, 3), (4, 5, 6))", dot({ 1, 2, 3 }, { 4, 5, 6 }), 32, 0, "");
    check_near(test, "norm((3, 4, 12))", norm({ 3, 4, 12 }), 13, 1e-15, "");
    check_near(test, "x cross y is z", angle_between(cross(x, y), z), 0, 0, " rad");
    check_near(test, "unit((0, 0, 5)) has length 1", norm(unit({ 0, 0, 5 })), 1, 1e-15, "");

    // The rotation that carries x onto y is a quarter turn about z
    check_near(test, "rotate_onto carries from onto to", angle_between(rotate_onto(x, x, y), y), 0, 1e-15, " rad");
    check_near(test, "rotate_onto keeps the axis", angle_between(rotate_onto(z, x, y), z), 0, 1e-15, " rad");

    const Vector3D v = unit({ 0.3, -0.5, 0.8 });
    const Vector3D turned = rotate_onto(v, x, y);
    check_near(test, "rotate_onto keeps the length", norm(turned), 1, 1e-15, "");
    check_near(test, "rotate_onto keeps the angle to the axis", angle_between(turned, z), angle_between(v, z), 1e-15,
               " rad");
    check_near(test, "rotate_onto with from = to changes nothing", angle_between(rotate_onto(v, y, y), v), 0, 0,
               " rad");

    // A small turn, as a running fix makes: a nautical mile is 2.9e-4 radians
    const double small = 2.9e-4;
    const Vector3D slightly = { cos(small), sin(small), 0 };
    check_near(test, "rotate_onto a small turn", angle_between(rotate_onto(z, x, slightly), z), 0, 1e-15, " rad");
    check_near(test, "rotate_onto a small turn, its angle", angle_between(rotate_onto(y, x, slightly), y), small,
               1e-15, " rad");
}

// A date typed past its month's end carried on; the weekday of a date
static void test_calendar(self_test_t *test) {
    static const struct {
        uint32_t year, month, day;
        uint32_t toYear, toMonth, toDay;
        const char *weekday;
    } dates[] = {
        { 2028, 2, 36, 2028, 3, 7, "Tue" },     // Ten days after 2028-02-26, a leap year
        { 2028, 3, 0, 2028, 2, 29, "Tue" },     // Day 0, the last of the month before
        { 2026, 13, 1, 2027, 1, 1, "Fri" },     // Month 13, January of the next year
        { 2026, 12, 15, 2026, 12, 15, "Tue" },  // A date as it is
        { 2100, 2, 29, 2100, 3, 1, "Mon" },     // 2100 is no leap year
        { 2000, 2, 29, 2000, 2, 29, "Tue" },    // 2000 is
    };

    for (const auto &date : dates) {
        uint32_t year = date.year;
        uint32_t month = date.month;
        uint32_t day = date.day;
        const bool changed = normalise_date(&year, &month, &day);
        const bool expectChange = date.year != date.toYear || date.month != date.toMonth || date.day != date.toDay;
        char name[64];
        snprintf(name, sizeof(name), "calendar: %04lu-%02lu-%02lu is %04lu-%02lu-%02lu %s", (unsigned long) date.year,
                 (unsigned long) date.month, (unsigned long) date.day, (unsigned long) date.toYear,
                 (unsigned long) date.toMonth, (unsigned long) date.toDay, date.weekday);
        check_true(test, name, changed == expectChange && year == date.toYear && month == date.toMonth &&
                               day == date.toDay && strcmp(weekday_name(year, month, day), date.weekday) == 0);
    }

    check_true(test, "calendar: February has 29 days in 2028, 28 in 2026",
               days_in_month(2028, 2) == 29 && days_in_month(2026, 2) == 28 && days_in_month(2026, 12) == 31);
}

void test_foundation(self_test_t *test) {
    test_angle_text(test);
    test_right_ascension_declination(test);
    test_vectors(test);
    test_calendar(test);
}
