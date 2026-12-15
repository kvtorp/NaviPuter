#include "angles.h"

#include <Arduino.h>

double rad2deg(double rads) {
    return RAD_TO_DEG * rads;
}

double deg2rad(double degs) {
    return DEG_TO_RAD * degs;
}

void right_ascension_declination(const Vector3D &direction, double *hours, double *degrees) {
    const double length = sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    const double longitude = rad2deg(atan2(direction.y, direction.x));

    *hours = (longitude < 0 ? longitude + 360 : longitude) / 15;
    *degrees = rad2deg(asin(direction.z / length));
}

// Hundredths of a second per unit, so that the rounding carries into the minutes and the units
static constexpr long HUNDREDTHS_PER_UNIT = 360000;

// The sign, and the angle in whole units, minutes, seconds and hundredths
static void split_hundredths(const double angle, const char **sign, long *units, long *minutes, long *seconds,
                             long *hundredths) {
    const long total = lround(fabs(angle) * HUNDREDTHS_PER_UNIT);

    *sign = angle < 0 && total != 0 ? "-" : "";
    *units = total / HUNDREDTHS_PER_UNIT;
    *minutes = total / 6000 % 60;
    *seconds = total / 100 % 60;
    *hundredths = total % 100;
}

void format_hms(char *text, const size_t size, const double hours) {
    // Such as the azimuth at a pole
    if (!isfinite(hours)) {
        snprintf(text, size, "undefined");
        return;
    }

    const char *sign = "";
    long units = 0;
    long minutes = 0;
    long seconds = 0;
    long hundredths = 0;
    split_hundredths(hours, &sign, &units, &minutes, &seconds, &hundredths);

    snprintf(text, size, "%s%ldh %02ldm %02ld.%02lds", sign, units, minutes, seconds, hundredths);
}

void format_dms(char *text, const size_t size, const double degrees) {
    // Such as the azimuth at a pole
    if (!isfinite(degrees)) {
        snprintf(text, size, "undefined");
        return;
    }

    const char *sign = "";
    long units = 0;
    long minutes = 0;
    long seconds = 0;
    long hundredths = 0;
    split_hundredths(degrees, &sign, &units, &minutes, &seconds, &hundredths);

    snprintf(text, size, "%s%ld° %02ld' %02ld.%02ld\"", sign, units, minutes, seconds, hundredths);
}

// The sign, the whole units and the minutes to a tenth, rounded so that it carries into the minutes and the units
static void split_tenths(const double angle, const char **sign, long *units, long *minutes, long *tenths) {
    const long total = lround(fabs(angle) * 600);

    *sign = angle < 0 && total != 0 ? "-" : "";
    *units = total / 600;
    *minutes = total / 10 % 60;
    *tenths = total % 10;
}

void format_dm(char *text, const size_t size, const double degrees) {
    if (!isfinite(degrees)) {
        snprintf(text, size, "undefined");
        return;
    }

    const char *sign = "";
    long units = 0;
    long minutes = 0;
    long tenths = 0;
    split_tenths(degrees, &sign, &units, &minutes, &tenths);

    snprintf(text, size, "%s%ld°%02ld.%ld'", sign, units, minutes, tenths);
}

void format_hm(char *text, const size_t size, const double hours) {
    if (!isfinite(hours)) {
        snprintf(text, size, "undefined");
        return;
    }

    const char *sign = "";
    long units = 0;
    long minutes = 0;
    long tenths = 0;
    split_tenths(hours, &sign, &units, &minutes, &tenths);

    snprintf(text, size, "%s%ldh %02ld.%ldm", sign, units, minutes, tenths);
}

// Rounded before it is wrapped, so that 359.96 shows as 000.0
void format_bearing(char *text, const size_t size, const double degrees) {
    if (!isfinite(degrees)) {
        snprintf(text, size, "undefined");
        return;
    }

    const double tenths = fmod(fmod(round(degrees * 10), 3600) + 3600, 3600);
    snprintf(text, size, "%05.1f°", tenths / 10);
}
