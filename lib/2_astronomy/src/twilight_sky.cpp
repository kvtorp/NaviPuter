#include "twilight_sky.h"
#include "ephemeris_files.h"
#include "stars_calc.h"
#include <logging.h>
#include <math.h>

static constexpr double DAY_MINUTES = 1440;

// The geocentric apparent direction of a body at a Julian date, UTC, and the pole of date then
static bool direction_at(const uint8_t body, const double julianDate, Vector3D *direction, Vector3D *pole) {
    almanac_t almanac;
    step0_set_time_body(&almanac, time_at(julianDate), body, { 0, 0, 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state != almanac_t::COMPLETE) {
        return false;
    }

    *direction = unit(almanac.step9.directionIcrs);
    *pole = almanac.step0.celestialPoleZAxis;
    return true;
}

static bool wrapComputeSky(twilight_sky_t *sky) {
    const bool sunFound = direction_at(SOLAR_SUN, sky->julianDate, &sky->sun, &sky->pole);

    if (!sunFound) {
        LOG_ERROR("ER0478", "Twilight sky: no Sun at JD %.1f", sky->julianDate);
        return false;
    }

    sky->sunDeclination = asin(dot(sky->sun, sky->pole));
    sky->antisun = sky->sun * -1.0;
    sky->north = unit(sky->pole - dot(sky->pole, sky->antisun) * sky->antisun);
    sky->east = unit(cross(sky->pole, sky->antisun));

    Vector3D pole = {};
    const uint32_t stars = starNames.countStars();
    const uint32_t solar = starNames.countSolarBodies();
    sky->bodyCount = 0;

    for (uint32_t n = 0; n < stars && n < STAR_BIT - 1; n++) {
        sky_body_place_t &place = sky->bodies[sky->bodyCount];
        place.body = STAR((uint8_t) n);
        const bool found = direction_at(place.body, sky->julianDate, &place.direction, &pole);
        sky->bodyCount += found ? 1 : 0;
    }

    for (uint32_t n = 0; n < solar && n <= SOLAR_SATURN; n++) {
        const uint8_t body = SOLAR((uint8_t) n);

        if (body == SOLAR_SUN || body == SOLAR_EARTH || body == SOLAR_BEAM || body == SOLAR_MOON) {
            continue;
        }

        sky_body_place_t &place = sky->bodies[sky->bodyCount];
        place.body = body;
        const bool found = direction_at(body, sky->julianDate, &place.direction, &pole);
        sky->bodyCount += found ? 1 : 0;
    }

    // The Moon's path through the date: the same for everyone within its parallax, a degree
    sky->moonFound = true;

    for (uint8_t hour = 0; hour <= TWILIGHT_MOON_HOURS && sky->moonFound; hour++) {
        const double julianDate = sky->julianDate - 0.5 + hour / 24.0;
        sky->moonFound = direction_at(SOLAR_MOON, julianDate, &sky->moon[hour], &pole);
    }

    if (!sky->moonFound) {
        LOG_ERROR("ER0479", "Twilight sky: the Moon's path could not be found");
    }

    return true;
}

bool compute_twilight_sky(const uint32_t year, const uint32_t month, const uint32_t day, twilight_sky_t *sky) {
    // Field by field: the chart is too large for a temporary on the stack
    sky->julianDate = julian_day_number(year, month, day);
    sky->bodyCount = 0;
    sky->moonFound = false;

    solarSystemEphemeris.begin();
    const bool done = wrapComputeSky(sky);
    solarSystemEphemeris.end();

    if (done) {
        LOG_STATUS("Twilight sky of JD %.1f: Sun at declination %.2f, %lu bodies, the Moon %s", sky->julianDate,
                   sky->sunDeclination * 180 / M_PI, (unsigned long) sky->bodyCount,
                   sky->moonFound ? "found" : "not found");
    }

    return done;
}

// The Sun's hour angle at a depression below the horizon, at a latitude; NAN if it never comes so deep, or so high
static double hour_angle(const double latitude, const double declination, const double depression) {
    const double cosine = (sin(-depression) - sin(latitude) * sin(declination)) / (cos(latitude) * cos(declination));

    return cosine < -1 || cosine > 1 ? NAN : acos(cosine);
}

double twilight_minutes(const twilight_sky_t &sky, const double latitude, const double depression) {
    const double atDepth = hour_angle(latitude, sky.sunDeclination, depression);
    const double atHorizon = hour_angle(latitude, sky.sunDeclination, 0);

    return (atDepth - atHorizon) / (2 * M_PI) * DAY_MINUTES;
}

double declination_of(const twilight_sky_t &sky, const Vector3D &direction) {
    const double sine = dot(direction, sky.pole);
    return asin(sine > 1 ? 1 : sine < -1 ? -1 : sine);
}

/*
 * The Sun's hour angle at sunset there, less the direction's right ascension east of the Sun's: its hour angle then.
 * The right ascensions as angles around the pole of date, between the two directions' parts across it
 */
bool sunset_view(const twilight_sky_t &sky, const Vector3D &direction, const double latitude, double *altitude,
                 double *azimuth) {
    const double sunset = hour_angle(latitude, sky.sunDeclination, SUNSET_DEPRESSION);

    if (isnan(sunset)) {
        return false;
    }

    const Vector3D sunAcross = sky.sun - dot(sky.sun, sky.pole) * sky.pole;
    const Vector3D across = direction - dot(direction, sky.pole) * sky.pole;
    const double eastOfSun = atan2(dot(cross(sunAcross, across), sky.pole), dot(sunAcross, across));
    const double hourAngle = sunset - eastOfSun;
    const double declination = declination_of(sky, direction);

    const double sine = sin(latitude) * sin(declination) + cos(latitude) * cos(declination) * cos(hourAngle);
    *altitude = asin(sine > 1 ? 1 : sine < -1 ? -1 : sine);
    *azimuth = atan2(-cos(declination) * sin(hourAngle),
                     sin(declination) * cos(latitude) - cos(declination) * sin(latitude) * cos(hourAngle));
    *azimuth = *azimuth < 0 ? *azimuth + 2 * M_PI : *azimuth;
    return true;
}
