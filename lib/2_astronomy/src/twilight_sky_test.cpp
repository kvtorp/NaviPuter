#include "stars_test.h"
#include "twilight_sky.h"
#include <self_test.h>
#include <observation_plan.h>
#include <angles.h>
#include <logging.h>
#include <memory>
#include <new>

/*
 * The twilight sky of midsummer 2026: its frame, the Sun's declination near the solstice's, the Moon's day of path, the
 * sunset zeniths against Skyfield's sunset, and the orange peels they lie on
 */
void test_twilight_sky(self_test_t *test) {
    // From the heap while the test runs, some 5 KB: kept static, it took that RAM for good, from the indexes built in
    // memory (ram_files.h), whose margin it ate (2026-12-17)
    std::unique_ptr<twilight_sky_t> held(new (std::nothrow) twilight_sky_t());

    if (!check_true(test, "Twilight sky: memory for the test", held != nullptr)) {
        return;
    }

    twilight_sky_t &sky = *held;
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

    // The Sun at the sunset of Tisvildeleje at midsummer: 90 degrees and 50' from the zenith, in the north-west, where
    // Skyfield has it at 317.176 degrees (day_almanac_test.cpp); the chart takes the Sun at noon, not at sunset
    Vector3D zenith = {};
    const bool sets = horizon_zenith(sky, deg2rad(56.06), false, &zenith);
    const Vector3D localNorth = unit(sky.pole - dot(sky.pole, zenith) * zenith);
    const Vector3D localEast = cross(localNorth, zenith);
    const double azimuth = rad2deg(atan2(dot(sky.sun, localEast), dot(sky.sun, localNorth))) + 360;
    check_true(test, "Twilight sky: the Sun sets at 56 degrees north at midsummer", sets);
    check_near(test, "Twilight sky: the Sun's zenith distance at sunset", rad2deg(acos(dot(sky.sun, zenith))),
               90 + 50.0 / 60, 0.001, "°");
    check_near(test, "Twilight sky: the Sun's azimuth at sunset", azimuth, 317.176, 0.2, "°");
    check_true(test, "Twilight sky: no sunset north of the polar circle at midsummer",
               !horizon_zenith(sky, deg2rad(67.5), false, &zenith));

    // The zeniths on the peels' middle line, from the northern end through the evening's to the southern
    double along[3] = {};
    double above[3] = {};
    const double latitudes[3] = { 60, 0, -60 };

    for (int n = 0; n < 3; n++) {
        horizon_zenith(sky, deg2rad(latitudes[n]), false, &zenith);
        peel_coordinates(sky, zenith, &along[n], &above[n]);
    }

    check_near(test, "Twilight sky: the zeniths on the middle line",
               rad2deg(fabs(above[0]) + fabs(above[1]) + fabs(above[2])), 0, 1e-6, "°");
    check_true(test, "Twilight sky: the zeniths from north to south along the peels",
               0 < along[0] && along[0] < along[1] && along[1] < along[2] && along[2] < M_PI);

    // The ends: the northern where the sunsets stop, at 90 - 23.44 less a little for the 50'
    double endAlong = 0;
    double endAbove = 0;
    peel_coordinates(sky, peel_end(sky, true), &endAlong, &endAbove);
    check_near(test, "Twilight sky: the northern end at along 0", rad2deg(fabs(endAlong) + fabs(endAbove)), 0, 1e-6,
               "°");
    check_near(test, "Twilight sky: the northern end's latitude", rad2deg(declination_of(sky, peel_end(sky, true))),
               90 - 23.436 - 50.0 / 60, 0.05, "°");

    // A planisphere's situation for the sunset zenith at 56 north: the device's own almanac puts the Sun at sunset, its
    // upper limb on the horizon, so its centre a semi-diameter, 16', down as the sextant sees it, refracted; in the
    // north-west, as Skyfield has it at Tisvildeleje; and the time in the evening of the date, UTC
    plan_situation_t situation;
    planned_body_t sun;
    horizon_zenith(sky, deg2rad(56.06), false, &zenith);
    horizon_situation(sky, zenith, false, &situation);
    const bool placed = place_planned_body(situation, SOLAR_SUN, 0, &sun);
    check_true(test, "Twilight sky: the Sun placed at the sunset situation", placed);
    check_near(test, "Twilight sky: the sunset situation's latitude", situation.position.latitude, 56.06, 0.01, "°");
    check_near(test, "Twilight sky: the Sun's sextant altitude in the sunset situation", rad2deg(sun.altitude),
               -16.0 / 60, 0.3, "°");
    check_near(test, "Twilight sky: the Sun's azimuth in the sunset situation", rad2deg(sun.azimuth), 317.176, 0.5,
               "°");
    check_true(test, "Twilight sky: the sunset situation in the evening of the date",
               situation.time.day == 21 && situation.time.hour >= 18);

    // Sunrise mirrors it: the morning's zeniths on the middle line from the northern end the other way round, and
    // the sunrise at 56 north in the north-east, 360 less the sunset's azimuth, in the small hours of the date, UTC
    for (int n = 0; n < 3; n++) {
        horizon_zenith(sky, deg2rad(latitudes[n]), true, &zenith);
        peel_coordinates(sky, zenith, &along[n], &above[n]);
    }

    check_near(test, "Twilight sky: the sunrise zeniths on the middle line",
               rad2deg(fabs(above[0]) + fabs(above[1]) + fabs(above[2])), 0, 1e-6, "°");
    check_true(test, "Twilight sky: the sunrise zeniths from north to south the other way along the peels",
               0 > along[0] && along[0] > along[1] && along[1] > along[2] && along[2] > -M_PI);

    horizon_zenith(sky, deg2rad(56.06), true, &zenith);
    horizon_situation(sky, zenith, true, &situation);
    const bool risen = place_planned_body(situation, SOLAR_SUN, 0, &sun);
    check_true(test, "Twilight sky: the Sun placed at the sunrise situation", risen);
    check_near(test, "Twilight sky: the Sun's sextant altitude in the sunrise situation", rad2deg(sun.altitude),
               -16.0 / 60, 0.3, "°");
    check_near(test, "Twilight sky: the Sun's azimuth in the sunrise situation", rad2deg(sun.azimuth),
               360 - 317.176, 0.5, "°");
    check_true(test, "Twilight sky: the sunrise situation in the morning of the date",
               situation.time.day == 21 && situation.time.hour < 6);

    // The chart: the northern end at the block's right edge on the middle line; the equator's sunset zenith on the
    // middle line, inside the block; the pole on the end column, the Sun's declination and the 50' from the end
    // towards the Sun, down at sunset and up at sunrise; the antisun beyond the reach
    twilight_point_t point;
    const bool endOn = twilight_chart_point(sky, peel_end(sky, true), false, &point);
    check_true(test, "Twilight chart: the northern end at the block's right edge, on the middle line",
               endOn && fabs(point.x) < 1e-6 && fabs(point.y) < 1e-6);
    horizon_zenith(sky, 0, false, &zenith);
    const bool equatorOn = twilight_chart_point(sky, zenith, false, &point);
    check_true(test, "Twilight chart: the equator's sunset zenith in the block, on the middle line",
               equatorOn && point.part == TWILIGHT_BLOCK && point.x < -1 && point.x > -179 && fabs(point.y) < 1e-6);
    const bool poleOn = twilight_chart_point(sky, sky.pole, false, &point);
    check_true(test, "Twilight chart: the pole on the northern end's column", poleOn && fabs(point.x) < 0.01);
    check_near(test, "Twilight chart: the pole towards the Sun at sunset", point.y, -(23.436 + 50.0 / 60), 0.05, "°");
    twilight_chart_point(sky, sky.pole, true, &point);
    check_near(test, "Twilight chart: the pole towards the Sun at sunrise, up", point.y, 23.436 + 50.0 / 60, 0.05,
               "°");
    check_true(test, "Twilight chart: the antisun beyond the reach", !twilight_chart_point(sky, sky.antisun, false,
                                                                                            &point));
}
