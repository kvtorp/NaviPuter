#include "stars_horizon.h"
#include "stars_calc.h"
#include <geodesy.h>
#include <logging.h>
#include <vector.h>


// A degree below the horizon, radians: the lowest a body can be seen, and the lowest Bennett's refraction holds for
static constexpr double LOWEST_OBSERVABLE_ALTITUDE = -M_PI / 180;

static constexpr int REFRACTION_ITERATIONS = 10;


/*
 * The refraction that lifts a geometric altitude to the apparent one: the inverse of step 4 of the sight reduction,
 * where Bennett takes the apparent altitude. Solved as the fixed point of R = R(h + R). Near the horizon R changes by
 * less than 0.3 of a change in the altitude, so each pass leaves less than 0.3 of the error; ten passes leave well under
 * 0.01" of the 35' at the horizon.
 */
static double refraction_at_geometric_altitude(const double geometricAltitude) {
    double refraction = 0;

    for (int i = 0; i < REFRACTION_ITERATIONS; i++) {
        refraction = refraction_at_apparent_altitude(geometricAltitude + refraction);
    }

    return refraction;
}


bool compute_horizon_position(almanac_t *almanac, const Vector3D &observerLocation, const double heightOfEye,
                              horizon_position_t *position) {

/*
 * The sight reduction goes from a sextant reading to the body's direction; this goes back from the direction to the
 * reading:
 * 1. compute_observer_position puts the observer on the ellipsoid, and the almanac's observer-dependent steps 7 to 11
 * run again: the parallax, up to a degree for the moon, and the diurnal aberration. No files are read
 * 2. The geometric altitude and the azimuth, around the geodetic vertical: the horizon of the eye and the sextant.
 * Step 6 of the reduction converts from this horizon to the geocentric one; here the geodetic vertical is at hand
 * 3. The refraction, the inverse of step 4
 * 4. The dip, the inverse of step 3
 * Of the centre of the body: step 5, the limb, is left out, as is the index error of step 2.
 */
    const bool positioned = compute_observer_position(almanac, observerLocation);

    if (!positioned) {
        LOG_ERROR("ER0462", "Observer position could not be computed for the horizon position");
        return false;
    }

    almanac->state = almanac_t::BODY_LOCATED;

    for (int i = 0; i < iterate_sky_position.length; i++) {
        iterate_sky_position.bullets[i](almanac);
    }

    if (almanac->state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0463", "Almanac could not be computed for the observer");
        return false;
    }

    // Both earth-fixed unit vectors: the body's direction from the observer, and the observer's plumb vertical
    const Vector3D &direction = almanac->step11.groundLocation;
    const Vector3D &up = almanac->step0.geodeticLocation;

    // atan2 keeps the precision near the zenith, where asin loses it
    position->geometricAltitude = atan2(dot(direction, up), norm(cross(direction, up)));

    Vector3D north = {};
    Vector3D east = {};
    const bool axesFound = horizon_axes(up, &north, &east);

    position->azimuth = NAN;

    if (axesFound) {
        const double azimuth = atan2(dot(direction, east), dot(direction, north));
        position->azimuth = azimuth < 0 ? azimuth + 2 * M_PI : azimuth;
    }

    // Further down it cannot be seen, and Bennett no longer gives its refraction
    position->observable = position->geometricAltitude >= LOWEST_OBSERVABLE_ALTITUDE;

    if (!position->observable) {
        return true;
    }

    position->refraction = refraction_at_geometric_altitude(position->geometricAltitude);
    position->apparentAltitude = position->geometricAltitude + position->refraction;

    position->dip = horizon_dip(heightOfEye, STANDARD_ATMOSPHERE_REFRACTION_COEFFICIENT);
    position->sextantAltitude = position->apparentAltitude + position->dip;

    return true;
}
