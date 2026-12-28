#include "twilight_sky.h"
#include "ephemeris_files.h"
#include "stars_calc.h"
#include <erfa.h>
#include <geodesy.h>
#include <logging.h>
#include <math.h>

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

// Told of the frame, with no body, or of a body placed, if anyone is listening
static void tell(const twilight_sky_t &sky, const sky_body_place_t *place, const twilight_placed placed,
                 void *context) {
    if (placed == nullptr) {
        return;
    }

    placed(sky, place, context);
}

static bool wrapComputeSky(twilight_sky_t *sky, const twilight_placed placed, void *context) {
    const bool sunFound = direction_at(SOLAR_SUN, sky->julianDate, &sky->sun, &sky->pole);

    if (!sunFound) {
        LOG_ERROR("ER0478", "Twilight sky: no Sun at JD %.1f", sky->julianDate);
        return false;
    }

    sky->sunDeclination = asin(dot(sky->sun, sky->pole));
    sky->antisun = sky->sun * -1.0;
    sky->north = unit(sky->pole - dot(sky->pole, sky->antisun) * sky->antisun);
    sky->east = unit(cross(sky->pole, sky->antisun));
    tell(*sky, nullptr, placed, context);

    Vector3D pole = {};
    const uint32_t stars = starNames.countStars();
    const uint32_t solar = starNames.countSolarBodies();
    sky->bodyCount = 0;

    for (uint32_t n = 0; n < stars && n < STAR_BIT - 1; n++) {
        sky_body_place_t &place = sky->bodies[sky->bodyCount];
        place.body = STAR((uint8_t) n);
        const bool found = direction_at(place.body, sky->julianDate, &place.direction, &pole);

        if (!found) {
            continue;
        }

        sky->bodyCount++;
        tell(*sky, &place, placed, context);
    }

    for (uint32_t n = 0; n < solar && n < SOLAR_BODY_COUNT; n++) {
        const uint8_t body = SOLAR((uint8_t) n);

        // The planets: the Sun sets the frame, the Moon has its path, the rest are for the calculations only
        if (body == SOLAR_SUN || body == SOLAR_MOON || !solar_used(body)) {
            continue;
        }

        sky_body_place_t &place = sky->bodies[sky->bodyCount];
        place.body = body;
        const bool found = direction_at(body, sky->julianDate, &place.direction, &pole);

        if (!found) {
            continue;
        }

        sky->bodyCount++;
        tell(*sky, &place, placed, context);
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

bool compute_twilight_sky(const uint32_t year, const uint32_t month, const uint32_t day, twilight_sky_t *sky,
                          const twilight_placed placed, void *context) {
    // Field by field: the chart is too large for a temporary on the stack
    sky->julianDate = julian_day_number(year, month, day);
    sky->bodyCount = 0;
    sky->moonFound = false;

    solarSystemEphemeris.begin();
    const bool done = wrapComputeSky(sky, placed, context);
    solarSystemEphemeris.end();

    if (done) {
        LOG_STATUS("Twilight sky of JD %.1f: Sun at declination %.2f, %lu bodies, the Moon %s", sky->julianDate,
                   sky->sunDeclination * 180 / M_PI, (unsigned long) sky->bodyCount,
                   sky->moonFound ? "found" : "not found");
    }

    return done;
}

double declination_of(const twilight_sky_t &sky, const Vector3D &direction) {
    const double sine = dot(direction, sky.pole);
    return asin(sine > 1 ? 1 : sine < -1 ? -1 : sine);
}

/*
 * The Sun's hour angle at sunset there; the zenith as far east of the Sun in right ascension at sunset, as far west at
 * sunrise, at the latitude. The right ascensions as angles around the pole of date
 */
bool horizon_zenith(const twilight_sky_t &sky, const double latitude, const bool rising, Vector3D *zenith) {
    const double cosine = (sin(-SUNSET_DEPRESSION) - sin(latitude) * sin(sky.sunDeclination)) /
                          (cos(latitude) * cos(sky.sunDeclination));

    if (cosine < -1 || cosine > 1) {
        return false;
    }

    const double hourAngle = rising ? -acos(cosine) : acos(cosine);
    const Vector3D sunAcross = unit(sky.sun - dot(sky.sun, sky.pole) * sky.pole);
    const Vector3D eastOfSun = cross(sky.pole, sunAcross);
    *zenith = cos(latitude) * (cos(hourAngle) * sunAcross + sin(hourAngle) * eastOfSun) + sin(latitude) * sky.pole;
    return true;
}

/*
 * The evening's zeniths lie east of the Sun by less than half a turn, so west of the antisun: around the axis from
 * north towards west; the morning's mirror them, from north towards east. The zeniths are 90 degrees and the
 * depression from the Sun: above them by the depression
 */
void peel_coordinates(const twilight_sky_t &sky, const Vector3D &direction, double *along, double *above) {
    const double sine = dot(direction, sky.antisun);
    *along = atan2(-dot(direction, sky.east), dot(direction, sky.north));
    *above = asin(sine > 1 ? 1 : sine < -1 ? -1 : sine) - SUNSET_DEPRESSION;
}

Vector3D peel_end(const twilight_sky_t &sky, const bool north) {
    return cos(SUNSET_DEPRESSION) * (north ? sky.north : sky.north * -1.0) + sin(SUNSET_DEPRESSION) * sky.antisun;
}

// The Earth's rotation angle a day of UT1, in turns: the sidereal day's
static constexpr double ROTATION_RATE = 1.00273781191135448;

/*
 * Longitude 0 has the zenith under it when the Earth's rotation angle is the zenith's right ascension: the first time
 * it is, from noon on for a sunset, noon to noon the next day; from midnight on for a sunrise, through the date
 */
void horizon_situation(const twilight_sky_t &sky, const Vector3D &zenith, const bool rising,
                       plan_situation_t *situation) {
    const double from = rising ? sky.julianDate - 0.5 : sky.julianDate;
    const double rightAscension = atan2(zenith.y, zenith.x);
    const double atFrom = eraEra00(from, TIME_UT1_UTC_DIFFERENCE);
    const double turn = fmod(fmod(rightAscension - atFrom, 2 * M_PI) + 2 * M_PI, 2 * M_PI);
    const double latitude = declination_of(sky, zenith) * 180 / M_PI;

    *situation = plan_situation_t();
    situation->known = true;
    situation->time = time_at(from + turn / (2 * M_PI * ROTATION_RATE));
    situation->position = position_at_lat_lon(latitude, 0);
}

/*
 * A cap: centred on its end of the zeniths, east up, out from the block. East is the antisun at sunset and the Sun at
 * sunrise; out, away from the block, is east of the antisun at sunset at both ends, west of it at sunrise
 */
static bool cap_point(const twilight_sky_t &sky, const Vector3D &direction, const bool north, const bool rising,
                      twilight_point_t *point) {
    const Vector3D zenith = peel_end(sky, north);
    const double cosine = dot(direction, zenith);
    const double fromZenith = acos(cosine > 1 ? 1 : cosine < -1 ? -1 : cosine) * 180 / M_PI;

    if (fromZenith > TWILIGHT_REACH) {
        return false;
    }

    const Vector3D east = rising ? sky.sun : sky.antisun;
    const Vector3D out = rising ? sky.east * -1.0 : sky.east;
    const Vector3D up = unit(east - dot(east, zenith) * zenith);
    const Vector3D across = direction - dot(direction, zenith) * zenith;
    const double length = norm(across);
    const double upwards = length > 0 ? dot(across, up) / length : 0;
    const double outwards = length > 0 ? dot(across, out) / length : 0;

    point->part = north ? TWILIGHT_NORTH_CAP : TWILIGHT_SOUTH_CAP;
    point->x = north ? fromZenith * outwards : -180 - fromZenith * outwards;
    point->y = fromZenith * upwards;
    return true;
}

/*
 * The block if the direction's peel holds a sunset zenith, or at sunrise a sunrise zenith, else the cap that reaches
 * it. In the block east is up: the antisun's side at sunset, the Sun's at sunrise
 */
bool twilight_chart_point(const twilight_sky_t &sky, const Vector3D &direction, const bool rising,
                          twilight_point_t *point) {
    double along = 0;
    double above = 0;
    peel_coordinates(sky, direction, &along, &above);

    if (rising ? along <= 0 : along >= 0) {
        point->part = TWILIGHT_BLOCK;
        point->x = -fabs(along) * 180 / M_PI;
        point->y = (rising ? -1 : 1) * above * 180 / M_PI;
        return fabs(above) * 180 / M_PI <= TWILIGHT_REACH;
    }

    return cap_point(sky, direction, true, rising, point) || cap_point(sky, direction, false, rising, point);
}
