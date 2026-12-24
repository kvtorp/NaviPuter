#include "geodesy.h"
#include <vector.h>
#include <geodesic.h>

static constexpr double DEGREES_PER_RADIAN = 180.0 / M_PI;

// On the ellipsoid, tan(geocentric latitude) = (1 - f)^2 tan(geodetic latitude)
static constexpr double LATITUDE_TANGENT_RATIO = (1 - WGS84_FLATTENING) * (1 - WGS84_FLATTENING);


position_coords position_at_location(const Vector3D &location) {
    const double horizontal = sqrt(location.x * location.x + location.y * location.y);

    position_coords result;
    result.latitude = atan2(location.z, LATITUDE_TANGENT_RATIO * horizontal) * DEGREES_PER_RADIAN;
    result.longitude = atan2(location.y, location.x) * DEGREES_PER_RADIAN;
    result.location = location;

    return result;
}

position_coords position_at_lat_lon(const double latitude, const double longitude) {
    const double geodetic_latitude = latitude / DEGREES_PER_RADIAN;
    const double longitude_radians = longitude / DEGREES_PER_RADIAN;
    // atan2 keeps the poles exact, where the tangent is infinite
    const double geocentric_latitude = atan2(LATITUDE_TANGENT_RATIO * sin(geodetic_latitude), cos(geodetic_latitude));

    position_coords result;
    result.latitude = latitude;
    result.longitude = longitude;
    result.location = Vector3D{
        .x = cos(geocentric_latitude) * cos(longitude_radians),
        .y = cos(geocentric_latitude) * sin(longitude_radians),
        .z = sin(geocentric_latitude)
    };

    return result;
}

double great_circle_nm(const Vector3D &a, const Vector3D &b) {
    // atan2 keeps its precision at small angles, where acos of the dot product does not
    return atan2(norm(cross(a, b)), dot(a, b)) * NM_PER_RADIAN;
}

bool horizon_axes(const Vector3D &up, Vector3D *north, Vector3D *east) {
    // The pole projected onto the horizon
    const Vector3D pole = { .x = 0, .y = 0, .z = 1 };
    const Vector3D north_raw = pole - dot(pole, up) * up;
    const double north_length = norm(north_raw);

    if (north_length < 1e-12) {
        return false;
    }

    *north = north_raw / north_length;
    *east = cross(*north, up);

    return true;
}

Vector3D ellipsoid_surface_point(const Vector3D &location) {
    // Where the ray from the earth's centre along the location meets the ellipsoid. For semi-axes a (equatorial) and
    // b (polar), and a unit location l, the radius along l is r = a b / sqrt(b^2 (l_x^2 + l_y^2) + a^2 l_z^2)
    const Vector3D unit_location = unit(location);
    const double a = WGS84_EQUATORIAL_RADIUS;
    const double b = WGS84_POLAR_RADIUS;
    const double radius = a * b / sqrt(b * b * (unit_location.x * unit_location.x + unit_location.y * unit_location.y) +
                                       a * a * unit_location.z * unit_location.z);

    return radius * unit_location;
}

Vector3D ellipsoid_normal(const Vector3D &surfacePoint) {
    // The gradient of x^2 / a^2 + y^2 / a^2 + z^2 / b^2
    const double a = WGS84_EQUATORIAL_RADIUS;
    const double b = WGS84_POLAR_RADIUS;

    return unit(Vector3D{
        .x = surfacePoint.x / (a * a),
        .y = surfacePoint.y / (a * a),
        .z = surfacePoint.z / (b * b)
    });
}

double normalise_course(const double course) {
    const double wrapped = fmod(course, 360.0);

    return wrapped < 0 ? wrapped + 360.0 : wrapped;
}

/*
 * Along a rhumb line of course C and length s, the meridian arc M grows by s cos C, and the longitude by tan C times
 * the growth of the isometric latitude psi. Equally, s sin C is the longitude difference over q, the growth of psi per
 * km of meridian arc over the run. Along a parallel q is at its limit, d psi / d M = 1 / (N cos phi).
 * The meridian arc and its inverse are Krueger's series in the third flattening n, to n^4: well under a millimetre.
 */
static constexpr double THIRD_FLATTENING = WGS84_FLATTENING / (2 - WGS84_FLATTENING);
static constexpr double ECCENTRICITY_SQUARED = WGS84_FLATTENING * (2 - WGS84_FLATTENING);

// km, the radius of the circle as long as a meridian
static constexpr double RECTIFYING_RADIUS = WGS84_EQUATORIAL_RADIUS / (1 + THIRD_FLATTENING) *
    (1 + THIRD_FLATTENING * THIRD_FLATTENING / 4 +
     THIRD_FLATTENING * THIRD_FLATTENING * THIRD_FLATTENING * THIRD_FLATTENING / 64);

// km, from the equator to a pole
static constexpr double QUARTER_MERIDIAN = RECTIFYING_RADIUS * M_PI / 2;

// km of meridian arc below which a run counts as along a parallel, where q is taken at its limit. A metre: q from the
// difference of psi is then still good to a part in a billion
static constexpr double PARALLEL_ARC = 0.001;

// km from the equator along the meridian, to a geodetic latitude in radians
static double meridian_arc(const double latitude) {
    const double n = THIRD_FLATTENING;
    const double n2 = n * n;
    const double n3 = n2 * n;
    const double n4 = n3 * n;

    return RECTIFYING_RADIUS * (latitude
                                - (3 * n / 2 - 9 * n3 / 16) * sin(2 * latitude)
                                + (15 * n2 / 16 - 15 * n4 / 32) * sin(4 * latitude)
                                - (35 * n3 / 48) * sin(6 * latitude)
                                + (315 * n4 / 512) * sin(8 * latitude));
}

// The geodetic latitude, radians, at a meridian arc in km
static double latitude_at_arc(const double arc) {
    const double n = THIRD_FLATTENING;
    const double n2 = n * n;
    const double n3 = n2 * n;
    const double n4 = n3 * n;
    const double mu = arc / RECTIFYING_RADIUS;

    return mu
           + (3 * n / 2 - 27 * n3 / 32) * sin(2 * mu)
           + (21 * n2 / 16 - 55 * n4 / 32) * sin(4 * mu)
           + (151 * n3 / 96) * sin(6 * mu)
           + (1097 * n4 / 512) * sin(8 * mu);
}

// The isometric latitude: the Mercator projection's northing on the ellipsoid, unbounded at the poles
static double isometric_latitude(const double latitude) {
    const double eccentricity = sqrt(ECCENTRICITY_SQUARED);

    return atanh(sin(latitude)) - eccentricity * atanh(eccentricity * sin(latitude));
}

// q, the growth of the isometric latitude per km of meridian arc, over a run between two latitudes in radians
static double parallel_scale(const double fromLatitude, const double toLatitude, const double fromArc,
                             const double toArc) {
    const double arc = toArc - fromArc;

    if (fabs(arc) < PARALLEL_ARC) {
        const double latitude = (fromLatitude + toLatitude) / 2;
        const double sine = sin(latitude);
        const double normal_radius = WGS84_EQUATORIAL_RADIUS / sqrt(1 - ECCENTRICITY_SQUARED * sine * sine);
        return 1 / (normal_radius * cos(latitude));
    }

    return (isometric_latitude(toLatitude) - isometric_latitude(fromLatitude)) / arc;
}

void loxodrome_course_distance(const position_coords &from, const position_coords &to, double *course,
                               double *distance) {
    const double from_latitude = from.latitude / DEGREES_PER_RADIAN;
    const double to_latitude = to.latitude / DEGREES_PER_RADIAN;
    const double from_arc = meridian_arc(from_latitude);
    const double to_arc = meridian_arc(to_latitude);
    const double longitude_difference = remainder(to.longitude - from.longitude, 360.0) / DEGREES_PER_RADIAN;

    // km north and east, the east on the scale of the meridian. To or from a pole q is unbounded, and east is 0
    const double northing = to_arc - from_arc;
    const double easting = longitude_difference / parallel_scale(from_latitude, to_latitude, from_arc, to_arc);

    *distance = hypot(northing, easting) / KM_PER_NM;
    *course = normalise_course(atan2(easting, northing) * DEGREES_PER_RADIAN);
}

bool loxodrome_destination(const position_coords &from, const double course, const double distance,
                           position_coords *destination) {
    const double course_radians = course / DEGREES_PER_RADIAN;
    const double from_latitude = from.latitude / DEGREES_PER_RADIAN;
    const double run = distance * KM_PER_NM;
    const double from_arc = meridian_arc(from_latitude);
    const double to_arc = from_arc + run * cos(course_radians);

    if (fabs(from.latitude) >= 90 || fabs(to_arc) >= QUARTER_MERIDIAN) {
        return false;
    }

    const double to_latitude = latitude_at_arc(to_arc);
    const double longitude_difference =
        run * sin(course_radians) * parallel_scale(from_latitude, to_latitude, from_arc, to_arc);
    const double longitude = from.longitude + longitude_difference * DEGREES_PER_RADIAN;
    // remainder gives [-180, 180]; -180 is the same meridian as 180
    const double wrapped = remainder(longitude, 360.0);

    *destination = position_at_lat_lon(to_latitude * DEGREES_PER_RADIAN, wrapped == -180.0 ? 180.0 : wrapped);
    return true;
}


// The ellipsoid for the geodesics, set up once: metres
static const geod_geodesic &wgs84_geodesic() {
    static geod_geodesic geodesic = {};
    static bool initialised = false;

    if (!initialised) {
        geod_init(&geodesic, WGS84_EQUATORIAL_RADIUS * 1000, WGS84_FLATTENING);
        initialised = true;
    }

    return geodesic;
}

static constexpr double METRES_PER_NM = KM_PER_NM * 1000;

// Under this, sin or cos of the azimuth at the equator counts as zero: a meridian, or the equator itself
static constexpr double NO_VERTEX_SINE = 1e-12;

geodesic_t geodesic_inverse(const position_coords &from, const position_coords &to) {
    geod_geodesicline line = {};
    geod_inverseline(&line, &wgs84_geodesic(), from.latitude, from.longitude, to.latitude, to.longitude,
                     GEOD_LATITUDE | GEOD_LONGITUDE | GEOD_AZIMUTH | GEOD_DISTANCE | GEOD_DISTANCE_IN);

    geodesic_t result;
    result.initialCourse = normalise_course(line.azi1);
    result.distance = line.s13 / METRES_PER_NM;

    double finalAzimuth = 0;
    geod_genposition(&line, GEOD_ARCMODE, line.a13, nullptr, nullptr, &finalAzimuth, nullptr, nullptr, nullptr,
                     nullptr, nullptr);
    result.finalCourse = normalise_course(finalAzimuth);

    // A meridian has its vertex at the pole, the equator everywhere
    if (fabs(line.salp0) < NO_VERTEX_SINE || fabs(line.calp0) < NO_VERTEX_SINE) {
        return result;
    }

    // The arc from the northward equator crossing to the start is sigma1; the vertices are at 90 and 270 degrees of
    // it. The first one ahead is within half a turn
    const double sigma1 = atan2(line.ssig1, line.csig1) * DEGREES_PER_RADIAN;
    double ahead = fmod(90 - sigma1, 180.0);
    ahead = ahead < 0 ? ahead + 180 : ahead;

    double latitude = 0;
    double longitude = 0;
    double metres = 0;
    geod_genposition(&line, GEOD_ARCMODE, ahead, &latitude, &longitude, nullptr, &metres, nullptr, nullptr, nullptr,
                     nullptr);

    result.vertexKnown = true;
    result.vertexOnLeg = ahead < line.a13;
    result.vertex = position_at_lat_lon(latitude, longitude);
    result.vertexDistance = metres / METRES_PER_NM;

    return result;
}

position_coords geodesic_point(const position_coords &from, const position_coords &to, const double fraction) {
    geod_geodesicline line = {};
    geod_inverseline(&line, &wgs84_geodesic(), from.latitude, from.longitude, to.latitude, to.longitude,
                     GEOD_LATITUDE | GEOD_LONGITUDE | GEOD_DISTANCE_IN);

    double latitude = 0;
    double longitude = 0;
    geod_genposition(&line, GEOD_NOFLAGS, line.s13 * fraction, &latitude, &longitude, nullptr, nullptr, nullptr,
                     nullptr, nullptr, nullptr);
    return position_at_lat_lon(latitude, longitude);
}

void geodesic_division(const position_coords &from, const position_coords &to, const uint32_t parts,
                       position_coords *points) {
    geod_geodesicline line = {};
    geod_inverseline(&line, &wgs84_geodesic(), from.latitude, from.longitude, to.latitude, to.longitude,
                     GEOD_LATITUDE | GEOD_LONGITUDE | GEOD_DISTANCE_IN);

    points[0] = from;
    points[parts] = to;

    // By distance, not by arc: equal arcs on the auxiliary sphere are not equal lengths on the ellipsoid
    for (uint32_t n = 1; n < parts; n++) {
        double latitude = 0;
        double longitude = 0;
        geod_genposition(&line, GEOD_NOFLAGS, line.s13 * n / parts, &latitude, &longitude, nullptr, nullptr,
                         nullptr, nullptr, nullptr, nullptr);
        points[n] = position_at_lat_lon(latitude, longitude);
    }
}
