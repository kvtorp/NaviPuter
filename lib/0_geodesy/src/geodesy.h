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

/*
 * Great circles on the WGS84 ellipsoid: geodesics, the shortest lines, by Karney's algorithm (GeographicLib, in
 * lib/0_geodesic), exact to round-off at any distance, nearly antipodal points too. On the sphere a geodesic is the
 * great circle; on the ellipsoid it is what the great circle stands for, within the 0.1 nm budget where a spherical
 * great circle is off by up to 0.5 %.
 */

// The geodesic from one position to another
typedef struct geodesic_t {
    double initialCourse = 0;       // Degrees true, at the start
    double finalCourse = 0;         // Degrees true, arriving
    double distance = 0;            // nm
    // The vertex: where the course is 090 or 270, the highest latitude of the geodesic. The first one ahead of the
    // start. None on a meridian or the equator
    bool vertexKnown = false;
    bool vertexOnLeg = false;       // The vertex ahead comes before the destination
    position_coords vertex = {};
    double vertexDistance = 0;      // nm from the start
} geodesic_t;

geodesic_t geodesic_inverse(const position_coords &from, const position_coords &to);

/*
 * The positions that cut the geodesic from one position to another into parts of equal length: parts + 1 of them,
 * from and to included, into points
 */
// The point a fraction of the way along the geodesic from one position to another, by distance: 0 from, 1 to
position_coords geodesic_point(const position_coords &from, const position_coords &to, double fraction);

void geodesic_division(const position_coords &from, const position_coords &to, uint32_t parts,
                       position_coords *points);

#endif //NAVIPUTER_GEODESY_H
