//
// Where a body is seen from a place on earth: the sight reduction run in reverse, for the almanac and for planning
//

#ifndef NAVIPUTER_STARS_HORIZON_H
#define NAVIPUTER_STARS_HORIZON_H

#include <stars_types.h>

// The refraction that lifts a geometric altitude to the apparent one, radians: Bennett's, which takes the apparent
// altitude, inverted by iterating. Good from about a degree below the horizon
double refraction_at_geometric_altitude(double geometricAltitude);

/*
 * The azimuth and altitude of a body for an observer at observerLocation, an earth-fixed location, at sea level, with
 * a height of eye in meters. The almanac is a complete one, for any observer; it is left complete, for this observer.
 *
 * Return value: false if the almanac is not complete, the location is a zero vector, or the almanac could not be
 * computed for the observer; the position is then not set.
 */
bool compute_horizon_position(almanac_t *almanac, const Vector3D &observerLocation, double heightOfEye,
                              horizon_position_t *position);

#endif //NAVIPUTER_STARS_HORIZON_H
