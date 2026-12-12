#include "stars_test.h"
#include "twilight_sky.h"
#include <self_test.h>
#include <angles.h>
#include <logging.h>

/*
 * The twilight sky of midsummer 2026: its frame, the Sun's declination near the solstice's, the Moon's day of path,
 * and the twilight's timing against the ring's own geometry: the deepest the Sun comes at a latitude is where the ring
 * of that depth reaches no further north, the antisun's declination plus its radius
 */
void test_twilight_sky(self_test_t *test) {
    static twilight_sky_t sky;
    const bool computed = compute_twilight_sky(2026, 6, 21, &sky);

    if (!check_true(test, "Twilight sky 2026-06-21: computed", computed)) {
        return;
    }

    const double square = fabs(dot(sky.north, sky.east)) + fabs(dot(sky.north, sky.antisun)) +
                          fabs(dot(sky.east, sky.antisun)) + fabs(norm(sky.north) - 1) + fabs(norm(sky.east) - 1);
    check_near(test, "Twilight sky: the frame square and of unit length", square, 0, 1e-9, "");

    // The solstice at 08:24 UTC: at noon, 23.436 degrees less a hundredth of a second of arc
    check_near(test, "Twilight sky: the Sun's declination at noon", rad2deg(sky.sunDeclination), 23.436, 0.01, "°");

    // East is the way right ascension grows: seen from inside, north to the right, east up
    check_true(test, "Twilight sky: east the way right ascension grows",
               dot(sky.east, cross(sky.pole, sky.antisun)) > 0);

    check_true(test, "Twilight sky: the stars and the planets placed", sky.bodyCount >= 60);

    // About 13 degrees a day, from 12 to 15 as it nears or leaves the Earth
    const double moonDay = rad2deg(acos(dot(sky.moon[0], sky.moon[TWILIGHT_MOON_HOURS])));
    check_true(test, "Twilight sky: the Moon's path found", sky.moonFound);
    check_near(test, "Twilight sky: the Moon's path through the day", moonDay, 13.5, 1.5, "°");

    // The ring 12 degrees deep reaches 90 - 12 - 23.44 = 54.56 degrees north: south of it nautical twilight ends,
    // north of it it does not
    const double edge = 90 - 12 - rad2deg(sky.sunDeclination);
    check_true(test, "Twilight sky: nautical twilight ends just south of the ring's edge",
               !isnan(twilight_minutes(sky, deg2rad(edge - 0.2), deg2rad(12))));
    check_true(test, "Twilight sky: nautical twilight lasts all night just north of it",
               isnan(twilight_minutes(sky, deg2rad(edge + 0.2), deg2rad(12))));

    // The Sun itself at sunset: its centre 50' down, at Tisvildeleje at midsummer in the north-west, where Skyfield
    // has it at 317.176 degrees (day_almanac_test.cpp); the chart takes the Sun at noon, not at sunset
    double altitude = 0;
    double azimuth = 0;
    const bool sets = sunset_view(sky, sky.sun, deg2rad(56.06), &altitude, &azimuth);
    check_true(test, "Twilight sky: the Sun sets at 56 degrees north at midsummer", sets);
    check_near(test, "Twilight sky: the Sun's altitude at sunset", rad2deg(altitude), -50.0 / 60, 0.001, "°");
    check_near(test, "Twilight sky: the Sun's azimuth at sunset", rad2deg(azimuth), 317.176, 0.2, "°");
    check_true(test, "Twilight sky: no sunset north of the polar circle at midsummer",
               !sunset_view(sky, sky.sun, deg2rad(67.5), &altitude, &azimuth));

    // At the equator, astronomical twilight: cos H = -sin 18 / cos 23.44, H = 109.7 degrees, 19.7 past the horizon's
    check_near(test, "Twilight sky: astronomical twilight's length at the equator, minutes",
               twilight_minutes(sky, 0, deg2rad(18)), 78.7, 0.5, "min");
}
