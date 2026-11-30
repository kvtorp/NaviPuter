//
// Created by kvtor on 30/11/2026.
//

#include "geodesy.h"
#include <vector.h>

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

void loxodrome_course_distance(const position_coords &from, const position_coords &to, double *course,
                               double *distance) {
    const double average_latitude_cosine = cos((from.latitude + to.latitude) / 2 / DEGREES_PER_RADIAN);
    const double longitude_difference = remainder(to.longitude - from.longitude, 360.0);

    // nm north and east
    const double northing = 60.0 * (to.latitude - from.latitude);
    const double easting = 60.0 * average_latitude_cosine * longitude_difference;

    *distance = sqrt(northing * northing + easting * easting);
    *course = normalise_course(atan2(easting, northing) * DEGREES_PER_RADIAN);
}

position_coords loxodrome_destination(const position_coords &from, const double course, const double distance) {
    const double course_radians = course / DEGREES_PER_RADIAN;
    const double latitude = from.latitude + distance * cos(course_radians) / 60.0;
    const double average_latitude_cosine = cos((from.latitude + latitude) / 2 / DEGREES_PER_RADIAN);
    const double longitude = from.longitude + distance * sin(course_radians) / (60.0 * average_latitude_cosine);
    // remainder gives [-180, 180]; -180 is the same meridian as 180
    const double wrapped = remainder(longitude, 360.0);

    return position_at_lat_lon(latitude, wrapped == -180.0 ? 180.0 : wrapped);
}
