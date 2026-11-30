//
// Created by kvtor on 30/11/2026.
//

#ifndef NAVIPUTER_GEODESY_H
#define NAVIPUTER_GEODESY_H

#include <basic_types.h>
#include <vector.h>

/*
 * The shape of the earth, and positions, distances and courses on it.
 *
 * A location is an earth-fixed geocentric unit vector pointing out a surface point. Latitudes are geodetic, in
 * degrees, longitudes east positive, in degrees. Courses are in degrees clockwise from true north, distances in nm.
 */

constexpr double AVERAGE_EARTH_RADIUS = 6371008.7714; // Average, m
constexpr double WGS84_EQUATORIAL_RADIUS = 6378.137; // km
constexpr double WGS84_FLATTENING = 1 / 298.257223563;
constexpr double WGS84_POLAR_RADIUS = WGS84_EQUATORIAL_RADIUS * (1 - WGS84_FLATTENING); // km

// A nautical mile is a minute of arc of a great circle
constexpr double RADIANS_PER_NM = M_PI / (180.0 * 60.0);
constexpr double NM_PER_RADIAN = 180.0 * 60.0 / M_PI;


// The complete position of a location: the location as given, and its latitude and longitude. The length of the
// location does not matter for the latitude and longitude
position_coords position_at_location(const Vector3D &location);

// The complete position of a latitude and longitude: both as given, and the location
position_coords position_at_lat_lon(double latitude, double longitude);

// Great circle distance between two locations, nm. Accurate at any angle, small ones too
double great_circle_nm(const Vector3D &a, const Vector3D &b);

/*
 * The horizontal axes at a point whose vertical is up, a unit vector: north towards the pole along the horizon, and
 * east. Up may be a geocentric location or a geodetic one (the ellipsoid normal), the axes are then of that horizon.
 * Return value: false at a pole, where north is undefined; the axes are then not set.
 */
bool horizon_axes(const Vector3D &up, Vector3D *north, Vector3D *east);

// The surface point of the WGS84 ellipsoid that a location points out, km, earth-fixed. A zero location gives NAN
Vector3D ellipsoid_surface_point(const Vector3D &location);

// The geodetic location at a surface point of the ellipsoid, km: the ellipsoid normal, the local plumb vertical
Vector3D ellipsoid_normal(const Vector3D &surfacePoint);

// A course into [0, 360)
double normalise_course(double course);

// Course and distance from one position to another along the rhumb line, by mid-latitude sailing. Across the
// antimeridian the shorter way round is taken
void loxodrome_course_distance(const position_coords &from, const position_coords &to, double *course,
                               double *distance);

// The position reached from one position along the rhumb line, by mid-latitude sailing. The longitude is kept in
// (-180, 180]
position_coords loxodrome_destination(const position_coords &from, double course, double distance);

#endif //NAVIPUTER_GEODESY_H
