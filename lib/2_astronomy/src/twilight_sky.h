//
// The twilight sky: a chart of the stars for anyone in twilight on a date, wherever they are. An emergency aid, to
// plan sights without a position: rough by intent, to have the sky in mind before the stars come out
//

#ifndef NAVIPUTER_TWILIGHT_SKY_H
#define NAVIPUTER_TWILIGHT_SKY_H

#include <stars_types.h>
#include <vector.h>

/*
 * At sunset the Sun is on everyone's west horizon and the antisun on everyone's east: every sunset observer's vertical
 * through the Sun is a great circle through the Sun and the antisun. These circles cut the sky like an orange's peels,
 * and the chart is drawn on them: along, around the Sun-antisun axis, from the sunset zeniths' northern end over the
 * evening's zeniths to their southern end; above, from the zeniths' circle towards the antisun. The zeniths' circle
 * ends where the sunsets stop, at latitude 90 less the Sun's declination. Sunrise mirrors it: the Sun on everyone's
 * east horizon, the same peels and the same ends, the morning's zeniths the circle's other half.
 *
 * The frame: the antisun, north (towards the celestial pole) and east (the way right ascension grows) from it. Unit
 * vectors, ICRS
 */
typedef struct sky_body_place_t {
    uint8_t body;
    Vector3D direction;             // Geocentric, apparent
} sky_body_place_t;

constexpr uint32_t TWILIGHT_MAX_BODIES = STAR_BIT - 1 + SOLAR_BODY_COUNT;
constexpr uint8_t TWILIGHT_MOON_HOURS = 24;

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

/*
 * As the chart is made, for one drawn as it is computed: once the Sun has set the frame, with no body; then as each
 * star and planet is placed, the body in the chart's list
 */
typedef void (*twilight_placed)(const twilight_sky_t &sky, const sky_body_place_t *placed, void *context);

// The chart of the date. False if the ephemeris does not give the Sun then; the rest is left out if not found
bool compute_twilight_sky(uint32_t year, uint32_t month, uint32_t day, twilight_sky_t *sky,
                          twilight_placed placed = nullptr, void *context = nullptr);

// Sunset as the almanacs have it: the upper limb on the horizon, refracted, the centre 50' below
constexpr double SUNSET_DEPRESSION = 50.0 / 60 * M_PI / 180;

// A direction's declination of date, radians
double declination_of(const twilight_sky_t &sky, const Vector3D &direction);

// The zenith at sunset, or sunrise, of the observer at a latitude, radians. False where the Sun does not set that day
bool horizon_zenith(const twilight_sky_t &sky, double latitude, bool rising, Vector3D *zenith);

/*
 * A direction on the peels, radians: along, from the zeniths' northern end, 0, towards the evening's zeniths, to their
 * southern end, pi; out of that, -pi to 0, the other half of the sky, the morning's zeniths from the northern end, 0,
 * to the southern, -pi. Above, from the zeniths' circle towards the
 * antisun: 90 degrees less its altitude for the observer whose zenith shares its peel
 */
void peel_coordinates(const twilight_sky_t &sky, const Vector3D &direction, double *along, double *above);

// The end of the sunset and the sunrise zeniths, north or south: along 0 or pi, above 0
Vector3D peel_end(const twilight_sky_t &sky, bool north);

/*
 * The situation of the observer under a sunset or sunrise zenith, for a planisphere: at its latitude, at longitude 0,
 * at the UTC of that sunset there, from noon of the date to noon the next day, or of that sunrise, through the date;
 * from the Earth's rotation. Rough, as the chart: the zenith's right ascension taken as from the CIO, a few tenths of a
 * degree. The place left to the caller
 */
void horizon_situation(const twilight_sky_t &sky, const Vector3D &zenith, bool rising, plan_situation_t *situation);

/*
 * The chart: the sky cut in orange peels, in three parts. The block: across, the zeniths, from the northern end at its
 * right edge to the southern at its left, 180 degrees; down each column, that observer's vertical through the Sun, the
 * zenith on the middle line. The caps: azimuthal equidistant, centred on the ends, the antisun's side up at sunset and
 * the Sun's at sunrise, out away from the block. So east is up and north to the right in both, and the sky is never
 * seen mirrored. All to TWILIGHT_REACH from the zeniths, 5 degrees above the horizon, at one scale throughout
 */
constexpr double TWILIGHT_REACH = 85;           // Degrees from the zenith

typedef enum : uint8_t { TWILIGHT_BLOCK, TWILIGHT_SOUTH_CAP, TWILIGHT_NORTH_CAP } twilight_part_t;

/*
 * A point of the chart, degrees: x to the right of the block's right edge, the northern end, so the block is -180 to
 * 0 and the northern cap reaches out to TWILIGHT_REACH; the southern cap is measured from the block's left edge, at
 * -180, out to -180 - TWILIGHT_REACH. y up from the middle line, the zeniths
 */
typedef struct twilight_point_t {
    twilight_part_t part = TWILIGHT_BLOCK;
    double x = 0;
    double y = 0;
} twilight_point_t;

// Where a direction is on the chart of a sunset, or a sunrise. False beyond the reach, 5 degrees above the horizon
bool twilight_chart_point(const twilight_sky_t &sky, const Vector3D &direction, bool rising, twilight_point_t *point);

#endif //NAVIPUTER_TWILIGHT_SKY_H
