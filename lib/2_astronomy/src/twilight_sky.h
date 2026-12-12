//
// The twilight sky: a chart of the stars for anyone in twilight on a date, wherever they are. An emergency aid, to
// plan sights without a position: rough by intent, to have the sky in mind before the stars come out
//

#ifndef NAVIPUTER_TWILIGHT_SKY_H
#define NAVIPUTER_TWILIGHT_SKY_H

#include <stars_types.h>
#include <vector.h>

/*
 * In twilight the Sun is 0 to 18 degrees below the horizon, so the zenith is 90 to 108 degrees from it: on a ring
 * around the antisun, 72 to 90 degrees out, the same ring for everyone at that moment. The Earth turns the zeniths
 * through it; the Sun moves a degree a day, so the ring is the date's. Around it, the stars any twilight sees.
 *
 * The chart's frame: the antisun at its centre, north (towards the celestial pole) and east (the way right ascension
 * grows) from it. A zenith on the ring has its latitude by north alone: the morning's and the evening's at one
 * latitude lie east and west of the antisun, mirrored. Unit vectors, ICRS
 */
typedef struct sky_body_place_t {
    uint8_t body;
    Vector3D direction;             // Geocentric, apparent
} sky_body_place_t;

constexpr uint32_t TWILIGHT_MAX_BODIES = STAR_BIT - 1 + SOLAR_SATURN + 1;
constexpr uint8_t TWILIGHT_MOON_HOURS = 24;

// The twilights stop at the polar circles: above them, a pole's planisphere does in a pinch
constexpr double POLAR_CIRCLE = (90 - 23.44) * M_PI / 180;

typedef struct twilight_sky_t {
    double julianDate = 0;          // Noon UTC of the date: the Sun, the planets and the stars then
    Vector3D sun = {};
    Vector3D pole = {};             // Of date
    double sunDeclination = 0;      // Radians
    Vector3D antisun = {};
    Vector3D north = {};
    Vector3D east = {};
    sky_body_place_t bodies[TWILIGHT_MAX_BODIES];   // The stars and the planets, not the Sun or the Moon
    uint32_t bodyCount = 0;
    Vector3D moon[TWILIGHT_MOON_HOURS + 1];         // Geocentric, at each hour of the date, 0h UTC to 24h
    bool moonFound = false;
} twilight_sky_t;

// The chart of the date. False if the ephemeris does not give the Sun then; the rest is left out if not found
bool compute_twilight_sky(uint32_t year, uint32_t month, uint32_t day, twilight_sky_t *sky);

/*
 * For a zenith at a latitude, radians, with the Sun a depression below the horizon, radians: the minutes since sunset,
 * in the evening, as until sunrise in the morning. NAN where the Sun does not come so deep there, or never sets
 */
double twilight_minutes(const twilight_sky_t &sky, double latitude, double depression);

// Sunset as the almanacs have it: the upper limb on the horizon, refracted, the centre 50' below
constexpr double SUNSET_DEPRESSION = 50.0 / 60 * M_PI / 180;

// A direction's declination of date, radians
double declination_of(const twilight_sky_t &sky, const Vector3D &direction);

/*
 * A direction as seen at sunset by an observer at a latitude, radians: its geometric altitude, and its azimuth from
 * north through east. False where the Sun does not set that day
 */
bool sunset_view(const twilight_sky_t &sky, const Vector3D &direction, double latitude, double *altitude,
                 double *azimuth);

#endif //NAVIPUTER_TWILIGHT_SKY_H
