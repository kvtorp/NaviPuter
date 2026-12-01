#ifndef NAVIPUTER_GEODESY_H
#define NAVIPUTER_GEODESY_H

#include <math.h>
#include <basic_types.h>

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

// On the unit sphere of the locations, a nautical mile is a minute of arc of a great circle
constexpr double RADIANS_PER_NM = M_PI / (180.0 * 60.0);
constexpr double NM_PER_RADIAN = 180.0 * 60.0 / M_PI;

// On the ellipsoid, a nautical mile is 1852 m, as a log measures it
constexpr double KM_PER_NM = 1.852;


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

/*
 * Rhumb lines on the WGS84 ellipsoid, exact: Mercator sailing with the ellipsoid's meridian arc and isometric
 * latitude, distances of 1852 m. The two functions are each other's inverse.
 */

// Course and distance from one position to another along the rhumb line. The shorter way round in longitude is
// taken, so a rhumb line that winds more than half a turn round a pole comes back as another one
void loxodrome_course_distance(const position_coords &from, const position_coords &to, double *course,
                               double *distance);

/*
 * The position reached from one position along the rhumb line. The longitude is kept in (-180, 180].
 * Return value: false if there is none: a rhumb line winds into a pole and ends there, so a run that would reach or
 * pass a pole, or that starts at one, has no destination. The destination is then not set.
 */
bool loxodrome_destination(const position_coords &from, double course, double distance,
                           position_coords *destination);

#endif //NAVIPUTER_GEODESY_H
