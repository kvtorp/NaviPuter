#include <vector.h>
#include <geodesy.h>
#include "stars_types.h"
#include "ephemeris_files.h"
#include "stars_calc.h"
#include <erfa.h>

#include <angles.h>
#include <logging.h>


void compute_julian_date(timepoint_t *timepoint) {
    // """Given a proleptic Gregorian date, return a Julian day int."""
    // Stolen from jplephem
    const uint32_t january_february = timepoint->month < 3 ? 1 : 0;
    const uint32_t a = +1461 * (timepoint->year + 4800 - january_february) / 4;
    const uint32_t b = 367 * (timepoint->month - 2 + january_february * 12) / 12;
    const uint32_t c = (timepoint->year + 4900 - january_february) / 100;
    const uint32_t d = 3 * c / 4;

    timepoint->julianDay = a + b - d - 32075 + timepoint->day - 1;
    timepoint->julianDateFraction = 0.5;

    double fractional_day = double(timepoint->second) / 60.0;
    fractional_day = (double(timepoint->minute) + fractional_day) / 60.0;
    fractional_day = (double(timepoint->hour) + fractional_day) / 24.0;

    timepoint->julianDateFraction += fractional_day;

    if (timepoint->julianDateFraction >= 1.0) {
        timepoint->julianDateFraction -= 1.0;
        timepoint->julianDay += 1;
    }

    timepoint->julianDate = double(timepoint->julianDay) + timepoint->julianDateFraction;
}


uint32_t julian_day_number(const uint32_t year, const uint32_t month, const uint32_t day) {
    timepoint_t timepoint;
    timepoint.year = year;
    timepoint.month = month;
    timepoint.day = day;
    timepoint.hour = 12;
    compute_julian_date(&timepoint);

    return timepoint.julianDay;
}

static constexpr double SECONDS_IN_DAY = 86400;

timepoint_t time_at(const double julianDate) {
    timepoint_t time;
    // A Julian day begins at noon; a date, half a day before
    const double sinceMidnight = julianDate + 0.5;
    uint32_t day = (uint32_t) floor(sinceMidnight);
    uint32_t seconds = (uint32_t) lround((sinceMidnight - day) * SECONDS_IN_DAY);

    if (seconds >= (uint32_t) SECONDS_IN_DAY) {
        seconds -= (uint32_t) SECONDS_IN_DAY;
        day++;
    }

    calendar_date_of(day, &time.year, &time.month, &time.day);
    time.hour = seconds / 3600;
    time.minute = seconds / 60 % 60;
    time.second = seconds % 60;
    compute_julian_date(&time);

    return time;
}

// Fliegel and Van Flandern (1968)
timepoint_t time_of_day_after(const timepoint_t &last, const uint32_t hour, const uint32_t minute,
                              const uint32_t second, bool *nextDay) {
    timepoint_t after;
    after.year = last.year;
    after.month = last.month;
    after.day = last.day;
    after.hour = hour;
    after.minute = minute;
    after.second = second;

    const int32_t lastSeconds = (int32_t) (last.hour * 3600 + last.minute * 60 + last.second);
    const int32_t afterSeconds = (int32_t) (hour * 3600 + minute * 60 + second);
    *nextDay = lastSeconds - afterSeconds > 12 * 3600;

    if (*nextDay) {
        calendar_date_of(julian_day_number(last.year, last.month, last.day) + 1, &after.year, &after.month, &after.day);
    }

    return after;
}

void calendar_date_of(const uint32_t julianDayNumber, uint32_t *year, uint32_t *month, uint32_t *day) {
    int64_t l = (int64_t) julianDayNumber + 68569;
    const int64_t n = 4 * l / 146097;
    l = l - (146097 * n + 3) / 4;
    const int64_t i = 4000 * (l + 1) / 1461001;
    l = l - 1461 * i / 4 + 31;
    const int64_t j = 80 * l / 2447;
    const int64_t k = l - 2447 * j / 80;
    l = j / 11;

    *day = (uint32_t) k;
    *month = (uint32_t) (j + 2 - 12 * l);
    *year = (uint32_t) (100 * (n - 49) + i + l);
}


void evaluate_chebyshev(const double normalised_time, const float *coefficients, double *position, double *speed) {
    // Evaluate a Chebyshev series (and its derivative) via Clenshaw's
    // recurrence, at domain position normalized_time in [-1, 1]."""
    const double two_x = 2.0 * normalised_time;
    const double time_scale = 2.0 / 86400;

    // Rolling Clenshaw recurrence state for the position series:
    // b_position holds b_{k+1}, b_pos_prev holds b_{k+2} from the standard
    // recurrence b_k = 2x*b_{k+1} - b_{k+2} + c_k.

    double b_position = 0.0;
    double b_position_previous = 0.0;

    double b_velocity = 0.0;
    double b_velocity_previous = 0.0;

    // Clenshaw loop running backwards from the top degree down to 1
    for (int i = CHEBYSHEV_DEGREE; i > 0; i--) {
        const double b_position_memory = b_position;
        const double b_velocity_memory = b_velocity;

        // Step 1: Update Derivative states (must use current position state 'b_position')
        b_velocity = two_x * b_velocity - b_velocity_previous + 2.0 * b_position;
        b_velocity_previous = b_velocity_memory;

        // Step 2: Update Position states
        b_position = two_x * b_position - b_position_previous + coefficients[i];
        b_position_previous = b_position_memory;
    }

    // Final combination steps for position
    *position = normalised_time * b_position - b_position_previous + coefficients[0];

    // Final combination steps for raw derivative
    // Step 3: Apply the time-scaling factor to get real-world velocity units
    // dx/dt = (dx/d_tau) * (d_tau/dt) where d_tau/dt = 2.0 / interval_seconds
    *speed = (b_position + normalised_time * b_velocity - b_velocity_previous) * time_scale;
}

void get_solar_vectors(const double normalised_time, const coefficient_set_t &coefficients, Vector3D *position,
                       Vector3D *velocity) {
    evaluate_chebyshev(normalised_time, coefficients.xCoefficients, &position->x, &velocity->x);
    evaluate_chebyshev(normalised_time, coefficients.yCoefficients, &position->y, &velocity->y);
    evaluate_chebyshev(normalised_time, coefficients.zCoefficients, &position->z, &velocity->z);
}


// Synced when loaded; OutOfBounds when no copy spans the day, else the record is damaged in every copy
RecordState load_solar_system_coefficients(uint8_t body, timepoint_t timepoint, coefficient_set_t *coefficients) {
    coefficient_result result = {};

    solarSystemEphemeris.getCoefficients(body, timepoint, &result);

    *coefficients = result.coefficients;

    return result.state;
}

// Why the almanac could not load its data, from the state of the read
static almanac_t::Reason load_failure(const RecordState state) {
    return state == RecordState::OutOfBounds ? almanac_t::OUT_OF_SPAN : almanac_t::DAMAGED;
}


// How far a time is from the star sample of a year to the next, as a fraction: the samples are at noon UTC on the 1st
// of January, as the PC script makes them. Negative before the year's sample
static double fraction_of_star_year(const timepoint_t &time, const uint32_t year) {
    timepoint_t start;
    start.year = year;
    start.month = 1;
    start.day = 1;
    start.hour = 12;
    compute_julian_date(&start);

    timepoint_t end = start;
    end.year = year + 1;
    compute_julian_date(&end);

    // The day and its fraction apart, to keep the precision
    const double sinceStart = ((double) time.julianDay - (double) start.julianDay) +
                              (time.julianDateFraction - start.julianDateFraction);
    const double yearLength = ((double) end.julianDay - (double) start.julianDay) +
                              (end.julianDateFraction - start.julianDateFraction);

    return sinceStart / yearLength;
}

/*
 * The barycentric direction and distance of a star at a time, between the two yearly samples around it. Interpolated
 * linearly in space, as the catalogue's space motion is linear: exact for it, where interpolating the directions alone
 * is not. The time must have its Julian date computed.
 */
RecordState get_star_vector(const uint8_t star, timepoint_t timepoint, Vector3D *direction, double *distance) {
    uint32_t year = timepoint.year;
    double fraction = fraction_of_star_year(timepoint, year);

    // Before noon on the 1st of January: between last year's sample and this year's
    if (fraction < 0) {
        year--;
        fraction = fraction_of_star_year(timepoint, year);
    }

    starPositions.begin();
    const position_result first = starPositions.getPosition(star, year);
    const position_result last = starPositions.getPosition(star, year + 1);
    starPositions.end();

    if (first.state != RecordState::Synced) {
        return first.state;
    }

    if (last.state != RecordState::Synced) {
        return last.state;
    }

    const Vector3D position = first.direction * (first.distance * (1 - fraction)) +
                              last.direction * (last.distance * fraction);

    *distance = norm(position);
    *direction = position / *distance;

    return RecordState::Synced;
}

static inline double clamp_unit(double value) {
    if (value < -1.0) return -1.0;
    if (value >  1.0) return  1.0;
    return value;
}

/*
 * The geometry shared by compute_intercepts and compute_left_intercept, see compute_intercepts for the method.
 * planePoint lies in the plane of the two body directions, planeNormal is the unit normal of that plane, along
 * left x right, and the intercepts are planePoint -/+ sqrt(zSquared) * planeNormal.
 * Only separationAngle is meaningful when the bodies coincide or are opposite; the others are then NaN or infinite.
 */
static void intersect_circles(
    const observation_t *leftBody,
    const observation_t *rightBody,
    double *separationAngle,
    Vector3D *planePoint,
    Vector3D *planeNormal,
    double *zSquared) {

    // The circles of position at the time of the fix
    const Vector3D leftDirection = leftBody->step8.groundLocation;
    const Vector3D rightDirection = rightBody->step8.groundLocation;

    const double axis_dot = dot(leftDirection, rightDirection);
    const double separation_angle_sine = norm(cross(leftDirection, rightDirection));

    // atan2 keeps its precision at small angles, where acos does not
    *separationAngle = atan2(separation_angle_sine, axis_dot);

    /* Orthonormal basis: leftDirection, basis_y in the plane of the two directions, and their cross product */
    const Vector3D basis_y = (rightDirection - axis_dot * leftDirection) / separation_angle_sine;
    *planeNormal = cross(leftDirection, basis_y);

    const double coord_x = cos(leftBody->step7.zenithAngle);
    const double coord_y = (cos(rightBody->step7.zenithAngle) - axis_dot * coord_x) / separation_angle_sine;

    *zSquared = 1.0 - coord_x * coord_x - coord_y * coord_y;
    *planePoint = leftDirection * coord_x + basis_y * coord_y;
}

bool compute_intercepts(
    const observation_t *leftBody,
    const observation_t *rightBody,
    Vector3D *intercept,
    Vector3D *inverseIntercept,
    pair_check_t *check,
    const bool handed) {

/*
 * Calculation:
 * Given two directions to observed bodies, as well as the zenith angle to each:
 * 1. Calculate the planes that each direction is normal to, with distance from origin so that the intersection
 * with the unit sphere is exactly the points where the observed zenith angle holds true
 * 2. Calculate the line of intersection of the two planes
 * 3. Calculate the intersection points of that line with the unit sphere, these are the intercepts, position estimates
 * 4. If an observer faces the smallest angle between the two observed bodies, and has the leftBody on his left hand side
 * and the rightBody on his right hand, intercept will be the estimate for his location, while inverseIntercept
 * will be the outlier position. If this ordering is not observed/unknown, both intercepts will be valid position estimates.
 * The inverse intercept is exactly the intercept of the pair taken in the opposite order: the point in the plane
 * does not depend on the order, and the plane normal changes sign
 * 5. The pair of bodies must be in general position: Not too close (more than 20 degrees), and providing two intercepts
 * that are at a distance of at least 1000 nm, which translates to a z_squared check: z_squared < 0.021
 * Zero-intercept and single-intercept pairs are rejected. Not where the pair is handed: the navigator has said which
 * body was on the left, so intercept is the position however near its twin, and only circles that do not cross at
 * all are rejected; how well they cross is still checked, in 6
 * 6. The lines of position must cross well: the azimuth difference at the intercept must be between 20 and 160
 * degrees. Near-parallel lines amplify any altitude error (the first-pass Moon parallax in particular) along the
 * line of position
 *
 * check gets the outcome, which check rejected the pair, and the values as far as the calculation gets, for
 * logging a rejection.
 *
 * Returns value: if both sight reductions are complete, and two distinct, well-conditioned solutions exist.
 */
    *check = pair_check_t{};

    if (leftBody->state != observation_t::COMPLETE || rightBody->state != observation_t::COMPLETE) {
        check->outcome = pair_check_t::NOT_COMPLETE;
        return false;
    }

    Vector3D plane_point;
    Vector3D plane_normal;
    double z_squared = 0;

    intersect_circles(leftBody, rightBody, &check->separationAngle, &plane_point, &plane_normal, &z_squared);
    check->zSquared = z_squared;

    /* Reject shallow central angles where sin(angle) is too small for accurate intercepts */
    if (check->separationAngle <= deg2rad(20.0)) {
        check->outcome = pair_check_t::TOO_CLOSE;
        return false;
    }

    if (z_squared <= (handed ? 0.0 : 0.021)) {
        check->outcome = pair_check_t::BARELY_CROSSING;
        return false;
    }

    const Vector3D z_component = plane_normal * sqrt(z_squared);
    const Vector3D candidate = plane_point - z_component;

    /*
     * Azimuth difference at the intercept: the angle between the two body directions projected onto the tangent
     * plane. The inverse intercept is the mirror image across the plane of the two bodies, so it has the same angle.
     * Written as a negated range check, so that a NaN (a body in the zenith) is rejected too.
     */
    const Vector3D &leftDirection = leftBody->step8.groundLocation;
    const Vector3D &rightDirection = rightBody->step8.groundLocation;
    const Vector3D left_tangent = unit(leftDirection - dot(leftDirection, candidate) * candidate);
    const Vector3D right_tangent = unit(rightDirection - dot(rightDirection, candidate) * candidate);
    check->azimuthDifference = acos(clamp_unit(dot(left_tangent, right_tangent)));

    if (!(check->azimuthDifference > deg2rad(20.0) && check->azimuthDifference < deg2rad(160.0))) {
        check->outcome = pair_check_t::CROSSING_BADLY;
        return false;
    }

    *inverseIntercept = plane_point + z_component;
    *intercept = candidate;

    return true;
}

bool compute_left_intercept(const observation_t *leftBody, const observation_t *rightBody, Vector3D *intercept) {

/*
 * The intercept of compute_intercepts, the left-handed one for the pair as given, without the general position
 * checks. For recomputing an intercept already accepted by compute_intercepts, after the observations have been
 * reduced again at a new observer location: the pair was well conditioned, and stays so.
 *
 * Return value: false if an observation is not complete, the bodies coincide or are opposite, or the circles no
 * longer meet; intercept is then untouched.
 */
    if (leftBody->state != observation_t::COMPLETE || rightBody->state != observation_t::COMPLETE) {
        return false;
    }

    double separation_angle = 0;
    Vector3D plane_point;
    Vector3D plane_normal;
    double z_squared = 0;

    intersect_circles(leftBody, rightBody, &separation_angle, &plane_point, &plane_normal, &z_squared);

    // Negated, so that NaN fails as well
    if (!(separation_angle > 1e-9 && separation_angle < M_PI - 1e-9 && z_squared > 0)) {
        return false;
    }

    *intercept = plane_point - plane_normal * sqrt(z_squared);

    return true;
}


bool compute_observer_position(almanac_t *almanac, const Vector3D &observerLocation) {

/*
 * Calculation:
 * Given a geocentric location (earth-fixed unit vector pointing out a surface point on earth), as produced by
 * compute_intercepts on the unit sphere, and a completed almanac entry:
 * 1. Find where the ray from earth's center along the location meets the WGS84 ellipsoid. For semi-axes
 * a (equatorial) and b (polar), and location l, the radius along l is
 *     r = a b / sqrt(b^2 (l_x^2 + l_y^2) + a^2 l_z^2)
 * and the surface point is s = r l (km, earth-fixed).
 * 2. Rotate s by +GAST about the pole into true-of-date (the inverse of almanac step 11), and from there into ICRS
 * to get the observer position. The almanac's step0 axes are the rows of the precession-nutation matrix, so the
 * inverse (the transpose) is s_x * X + s_y * Y + s_z * Z.
 * 3. The geodetic location is the ellipsoid normal at s, proportional to (s_x / a^2, s_y / a^2, s_z / b^2).
 * The vertical deflection is the angle between the geocentric and geodetic locations.
 * 4. The true azimuth is measured in the observer's physical horizon, i.e. around the geodetic location, which is
 * what the sextant's horizon and the compass refer to. north = celestial pole projected onto that horizon,
 * east = north x up, and the azimuth is atan2(d . east, d . north), in [0, 2*PI), clockwise from true north.
 * d is the almanac's earth-fixed direction (step 11), so everything is in the same frame.
 *
 * Sea level is assumed, and polar motion is ignored (~10 m).
 * The azimuth is based on the almanac's direction, so it carries whatever parallax the almanac was computed with.
 *
 * Results are stored in almanac->step0: observerPosition, geodeticLocation, verticalDeflection and
 * trueAzimuth. The almanac state is not changed; rewinding it for the next iteration is up to the caller.
 *
 * Return value: false if the almanac is not complete or the location is a zero vector; the almanac is then left
 * untouched. At the poles all values are valid except trueAzimuth, which is undefined and set to NAN.
 */
    if (almanac->state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0401", "Almanac not complete, cannot compute observer position");
        return false;
    }

    const double length = norm(observerLocation);

    if (length == 0) {
        LOG_ERROR("ER0402", "Location is a zero vector, cannot compute observer position");
        return false;
    }

    const Vector3D location = observerLocation / length;
    const Vector3D surface_point = ellipsoid_surface_point(location);

    const double cos_gast = cos(almanac->step0.angleGAST);
    const double sin_gast = sin(almanac->step0.angleGAST);
    const Vector3D surface_point_of_date = {
        .x = cos_gast * surface_point.x - sin_gast * surface_point.y,
        .y = sin_gast * surface_point.x + cos_gast * surface_point.y,
        .z = surface_point.z
    };

    almanac->step0.observerPosition =
        surface_point_of_date.x * almanac->step0.equinoxXAxis +
        surface_point_of_date.y * almanac->step0.equatorYAxis +
        surface_point_of_date.z * almanac->step0.celestialPoleZAxis;

    const Vector3D geodetic_location = ellipsoid_normal(surface_point);

    // atan2 keeps precision for these small angles
    almanac->step0.geodeticLocation = geodetic_location;
    almanac->step0.verticalDeflection =
        atan2(norm(cross(geodetic_location, location)), dot(geodetic_location, location));

    Vector3D north = {};
    Vector3D east = {};
    const bool axesFound = horizon_axes(geodetic_location, &north, &east);

    if (!axesFound) {
        almanac->step0.trueAzimuth = NAN;
        return true;
    }

    const Vector3D &direction = almanac->step11.groundLocation;
    double azimuth = atan2(dot(direction, east), dot(direction, north));

    if (azimuth < 0) {
        azimuth += 2 * M_PI;
    }

    almanac->step0.trueAzimuth = azimuth;

    return true;
}


bool reduce_at_location(observation_t *observation, const Vector3D &observerLocation) {

/*
 * Reduces a complete observation again, for an observer at observerLocation (an earth-fixed geocentric location,
 * as made by averaging intercepts):
 * 1. compute_observer_position sets the observer position, geodetic location, vertical deflection and true azimuth
 * in the almanac. The azimuth comes from the previous reduction's direction; iterating takes care of that
 * 2. The almanac is rewound to BODY_LOCATED, and the observer-dependent steps 7 to 11 are run again: no files read
 * 3. The observation is rewound to ALMANAC_COMPUTED, and steps 2 to 8 are run again. Steps 2 to 4 give the same
 * result as before; step 5 depends on the observer through the body's angular radius, step 6 through the location,
 * step 8 through the run from the location
 * 4. The location is recorded in step0.observerLocation
 *
 * Return value: false if the observation was not complete, or the reduction failed; the observation is then in
 * state ERROR, apart from a not complete one, which is untouched.
 */
    if (observation->state != observation_t::COMPLETE) {
        LOG_ERROR("ER0439", "Observation not complete, cannot reduce it at a location");
        return false;
    }

    almanac_t *almanac = &observation->step1.almanac;

    const bool positioned = compute_observer_position(almanac, observerLocation);

    if (!positioned) {
        LOG_ERROR("ER0440", "Observer position could not be computed");
        observation->state = observation_t::ERROR;
        return false;
    }

    almanac->state = almanac_t::BODY_LOCATED;

    for (int i = 0; i < iterate_sky_position.length; i++) {
        iterate_sky_position.bullets[i](almanac);
    }

    if (almanac->state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0441", "Almanac could not be computed at the location");
        observation->state = observation_t::ERROR;
        return false;
    }

    observation->step0.observerLocation = observerLocation;
    observation->state = observation_t::ALMANAC_COMPUTED;

    // Step 1 skips itself, as the almanac is already computed
    for (int i = 0; i < reduce_sight.length; i++) {
        reduce_sight.bullets[i](observation);
    }

    if (observation->state != observation_t::COMPLETE) {
        LOG_ERROR("ER0442", "Sight could not be reduced at the location");
        observation->state = observation_t::ERROR;
        return false;
    }

    return true;
}


bool reduce_for_fix(observation_t *observation, const Vector3D &fixLocation) {

/*
 * Reduces a complete observation for a fix at fixLocation. With a run, the observer was elsewhere at the sight: back
 * from the fix along the rhumb line of the run. The sight is reduced there, where its parallax and vertical are, and
 * step 8 moves its circle of position on to the fix. Without a run, it is reduced at the fix.
 *
 * Return value: as reduce_at_location. Also false if the rhumb line back from the fix reaches a pole; the
 * observation is then in state ERROR.
 */
    position_coords atSight = position_at_location(fixLocation);

    if (observation->step0.runDistance != 0) {
        const double backwards = normalise_course(rad2deg(observation->step0.runCourse) + 180);
        const bool found =
            loxodrome_destination(position_at_location(fixLocation), backwards, observation->step0.runDistance,
                                  &atSight);

        if (!found) {
            LOG_ERROR("ER0465", "The run back from the fix to the sight reaches a pole");
            observation->failure = observation_t::RUN_REACHES_POLE;
            observation->state = observation_t::ERROR;
            return false;
        }
    }

    return reduce_at_location(observation, atSight.location);
}


/*
 * The Earth's orientation at an instant, the same for every body: the precession-nutation matrix (IAU 2006/2000A, its
 * 1365 terms most of an almanac's time) and the apparent sidereal time. The last instant's is kept, and taken again
 * when the instant is the very same, so that the sky of many bodies at one time is computed once; the values are
 * exactly those computed
 */
static struct {
    bool kept = false;
    uint32_t julianDay = 0;
    double julianDateFraction = 0;
    double precessionNutation[3][3] = {};
    double angleGAST = 0;
    // Held (hold_earth_orientation): the precession-nutation kept for every instant, and the equation of the origins
    // with it, GAST = ERA - EO; only the Earth Rotation Angle is computed for each instant
    bool held = false;
    double equationOfOrigins = 0;
} earthOrientation;

void hold_earth_orientation(const timepoint_t timepoint) {
    timepoint_t time = timepoint;
    compute_julian_date(&time);

    eraPnm06a(time.julianDay, time.julianDateFraction + TIME_TT_UTC_DIFFERENCE_JD, earthOrientation.precessionNutation);
    earthOrientation.angleGAST = eraGst06(time.julianDay, time.julianDateFraction + TIME_UT1_UTC_DIFFERENCE,
                                          time.julianDay, time.julianDateFraction + TIME_TT_UTC_DIFFERENCE_JD,
                                          earthOrientation.precessionNutation);
    earthOrientation.equationOfOrigins =
        eraEra00(time.julianDay, time.julianDateFraction + TIME_UT1_UTC_DIFFERENCE) - earthOrientation.angleGAST;
    earthOrientation.julianDay = time.julianDay;
    earthOrientation.julianDateFraction = time.julianDateFraction;
    earthOrientation.kept = true;
    earthOrientation.held = true;
}

void release_earth_orientation() {
    earthOrientation.held = false;
    earthOrientation.kept = false;
}

static void set_earth_orientation(almanac_t *almanac) {
    const timepoint_t &time = almanac->step0.timepoint;
    const bool same = earthOrientation.kept && earthOrientation.julianDay == time.julianDay &&
                      earthOrientation.julianDateFraction == time.julianDateFraction;

    if (earthOrientation.held && !same) {
        earthOrientation.angleGAST =
            eraAnp(eraEra00(time.julianDay, time.julianDateFraction + TIME_UT1_UTC_DIFFERENCE) -
                   earthOrientation.equationOfOrigins);
        earthOrientation.julianDay = time.julianDay;
        earthOrientation.julianDateFraction = time.julianDateFraction;
    }

    if (!earthOrientation.held && !same) {
        eraPnm06a(time.julianDay, time.julianDateFraction + TIME_TT_UTC_DIFFERENCE_JD,
                  earthOrientation.precessionNutation);
        earthOrientation.angleGAST = eraGst06(time.julianDay, time.julianDateFraction + TIME_UT1_UTC_DIFFERENCE,
                                              time.julianDay, time.julianDateFraction + TIME_TT_UTC_DIFFERENCE_JD,
                                              earthOrientation.precessionNutation);
        earthOrientation.julianDay = time.julianDay;
        earthOrientation.julianDateFraction = time.julianDateFraction;
        earthOrientation.kept = true;
    }

    const double (&pn)[3][3] = earthOrientation.precessionNutation;
    almanac->step0.equinoxXAxis = { .x = pn[0][0], .y = pn[0][1], .z = pn[0][2] };
    almanac->step0.equatorYAxis = { .x = pn[1][0], .y = pn[1][1], .z = pn[1][2] };
    almanac->step0.celestialPoleZAxis = { .x = pn[2][0], .y = pn[2][1], .z = pn[2][2] };
    almanac->step0.angleGAST = earthOrientation.angleGAST;
}

void step0_set_time_body(almanac_t *almanac, const timepoint_t timepoint, const uint8_t body, Vector3D observerPosition) {
    if (almanac->state != almanac_t::NEW) {
        return;
    }

    almanac->state = almanac_t::ERROR;

    if (!IS_SOLAR(body) && !IS_STAR(body)) {
        LOG_ERROR("ER0403", "Neither planet nor star");
        almanac->step0.body = SOLAR_INVALID;
        almanac->reason = almanac_t::BAD_BODY;
        return;
    }

    almanac->step0.body = body;
    almanac->step0.observerPosition = observerPosition;

    almanac->step0.timepoint = timepoint;

    compute_julian_date(&almanac->step0.timepoint);

    almanac->step0.timepoint.chebyshevTime = 2 * almanac->step0.timepoint.julianDateFraction - 1;

    set_earth_orientation(almanac);

    almanac->state = almanac_t::TIME_BODY_SET;
}

void step1_compute_earth(almanac_t *almanac) {

    if (almanac->state != almanac_t::TIME_BODY_SET) {
        return;
    }

    almanac->state = almanac_t::ERROR;

    solarSystemEphemeris.begin();

    const RecordState beam_coefficients_read = load_solar_system_coefficients(
        EARTH_CENTRE,
        almanac->step0.timepoint,
        &almanac->step1.beam);

    if (beam_coefficients_read != RecordState::Synced) {
        solarSystemEphemeris.end();
        almanac->reason = load_failure(beam_coefficients_read);
        LOG_ERROR("ER0404", "No coefficients for BEAM");
        return;
    }

    const RecordState earth_coefficients_read = load_solar_system_coefficients(
        SOLAR_EARTH,
        almanac->step0.timepoint,
        &almanac->step1.earth);

    if (earth_coefficients_read != RecordState::Synced) {
        solarSystemEphemeris.end();
        almanac->reason = load_failure(earth_coefficients_read);
        LOG_ERROR("ER0405", "No coefficients for earth");
        return;
    }

    solarSystemEphemeris.end();

    Vector3D A = {.x = 0, .y = 0, .z = 0};
    Vector3D B = {.x = 0, .y = 0, .z = 0};
    Vector3D V1 = {.x = 0, .y = 0, .z = 0};
    Vector3D V2 = {.x = 0, .y = 0, .z = 0};

    get_solar_vectors(
        almanac->step0.timepoint.chebyshevTime,
        almanac->step1.beam,
        &A, &V1);

    get_solar_vectors(
        almanac->step0.timepoint.chebyshevTime,
        almanac->step1.earth,
        &B, &V2);

    almanac->step1.earthPosition = A + B;
    almanac->step1.earthVelocity = V1 + V2;

    almanac->state =
            IS_STAR(almanac->step0.body) ? almanac_t::BODY_IS_STAR : almanac_t::BODY_IS_SOLAR;
}

void step2_compute_solar(almanac_t *almanac) {
    if (almanac->state != almanac_t::BODY_IS_SOLAR) {
        return;
    }

    almanac->state = almanac_t::ERROR;

    Vector3D A = {.x = 0, .y = 0, .z = 0};
    Vector3D B = {.x = 0, .y = 0, .z = 0};
    Vector3D Vdummy = {.x = 0, .y = 0, .z = 0};

    const RecordState body_coefficients_read = load_solar_system_coefficients(
        almanac->step0.body,
        almanac->step0.timepoint,
        &almanac->step2.body);

    if (body_coefficients_read != RecordState::Synced) {
        almanac->reason = load_failure(body_coefficients_read);
        LOG_ERROR("ER0406", "No coefficients for body");
        return;
    }

    if (NEEDS_CENTRE(almanac->step0.body)) {
        get_solar_vectors(
            almanac->step0.timepoint.chebyshevTime,
            almanac->step1.beam,
            &A, &Vdummy);
    } else {
        A = {.x = 0, .y = 0, .z = 0};
    }

    get_solar_vectors(
        almanac->step0.timepoint.chebyshevTime,
        almanac->step2.body,
        &B, &Vdummy);

    almanac->step2.preLightPosition = A + B;

    almanac->step2.distance = norm(almanac->step1.earthPosition - (A + B));

    almanac->state = almanac_t::TRIAL_DISTANCE_KNOWN;
}

void step3_compute_ls_travel_time(almanac_t *almanac) {
    if (almanac->state != almanac_t::TRIAL_DISTANCE_KNOWN) {
        return;
    }

    almanac->state = almanac_t::ERROR;

    constexpr double LIGHTSPEED_DAY = LIGHTSPEED * 24 * 60 * 60; // km/day
    const double fractional_day = almanac->step2.distance / LIGHTSPEED_DAY;

    almanac->step3.timepoint = almanac->step0.timepoint;
    almanac->step3.timepoint.year = 0;
    almanac->step3.timepoint.month = 0;
    almanac->step3.timepoint.day = 0;
    almanac->step3.timepoint.hour = 0;
    almanac->step3.timepoint.minute = 0;
    almanac->step3.timepoint.second = 0;

    almanac->step3.timepoint.julianDateFraction -= fractional_day;

    if (almanac->step3.timepoint.julianDateFraction < 0) {
        almanac->step3.timepoint.julianDateFraction += 1;
        almanac->step3.timepoint.julianDay -= 1;
    }

    almanac->step3.timepoint.julianDate =
            double(almanac->step3.timepoint.julianDay) +
            almanac->step3.timepoint.julianDateFraction;

    almanac->step3.timepoint.chebyshevTime = 2 * almanac->step3.timepoint.julianDateFraction - 1;

    almanac->state = almanac_t::LIGHT_TIME_ESTIMATED;
}

void step4_get_ls_chebyshev(almanac_t *almanac) {
    if (almanac->state != almanac_t::LIGHT_TIME_ESTIMATED) {
        return;
    }

    almanac->state = almanac_t::ERROR;
    RecordState beam_coefficients_read = RecordState::Synced;

    if (NEEDS_CENTRE(almanac->step0.body)) {
        beam_coefficients_read = load_solar_system_coefficients(
            EARTH_CENTRE,
            almanac->step3.timepoint,
            &almanac->step4.beam);
    } else {
        almanac->step4.beam = coefficient_set_t{};
    }

    if (beam_coefficients_read != RecordState::Synced) {
        almanac->reason = load_failure(beam_coefficients_read);
        LOG_ERROR("ER0407", "No coefficients for BEAM, light time");
        return;
    }

    const RecordState body_coefficients_read = load_solar_system_coefficients(
        almanac->step0.body,
        almanac->step3.timepoint,
        &almanac->step4.body);

    if (body_coefficients_read != RecordState::Synced) {
        almanac->reason = load_failure(body_coefficients_read);
        LOG_ERROR("ER0408", "No coefficients for body, light time");
        return;
    }

    almanac->state = almanac_t::LIGHT_TIME_COEFFICIENTS_LOADED;
}

void step5_compute_ls_corrected_position(almanac_t *almanac) {
    if (almanac->state != almanac_t::LIGHT_TIME_COEFFICIENTS_LOADED) {
        return;
    }

    almanac->state = almanac_t::ERROR;

    Vector3D A = {.x = 0, .y = 0, .z = 0};
    Vector3D B = {.x = 0, .y = 0, .z = 0};
    Vector3D VA = {.x = 0, .y = 0, .z = 0};
    Vector3D VB = {.x = 0, .y = 0, .z = 0};

    get_solar_vectors(
        almanac->step3.timepoint.chebyshevTime,
        almanac->step4.beam,
        &A, &VA);
    get_solar_vectors(
        almanac->step3.timepoint.chebyshevTime,
        almanac->step4.body,
        &B, &VB);

    almanac->step5.position = A + B;
    // A beam left out is all zero, its velocity too
    almanac->step5.velocity = VA + VB;

    almanac->state = almanac_t::BODY_LOCATED;
}

void step6_compute_star_direction(almanac_t *almanac) {
    if (almanac->state != almanac_t::BODY_IS_STAR) {
        return;
    }

    almanac->state = almanac_t::ERROR;

    const RecordState star_read = get_star_vector(
        almanac->step0.body,
        almanac->step0.timepoint,
        &almanac->step6.direction, &almanac->step6.distance);

    if (star_read != RecordState::Synced) {
        almanac->reason = load_failure(star_read);
        LOG_ERROR("ER0409", "No direction for star");
        return;
    }

    almanac->state = almanac_t::BODY_LOCATED;
}

/*
 * Everything up to here is independent of the observer's position (light time is computed from earth's center).
 * To iterate on a new observer position: set step0.observerPosition, rewind the state to BODY_LOCATED, and run
 * steps 7 to 11 again.
 */
void step7_add_observer_position(almanac_t *almanac) {
    if (almanac->state != almanac_t::BODY_LOCATED) {
        return;
    }

    almanac->step7.observerPosition = almanac->step1.earthPosition + almanac->step0.observerPosition;

    // Diurnal velocity: omega x r, with the rotation axis along the celestial intermediate pole.
    // Up to 0.465 km/s at the equator, i.e. up to 0.32" of aberration. Zero on the geocentric pass.
    const Vector3D diurnal_velocity =
        EARTH_ROTATION_RATE * cross(almanac->step0.celestialPoleZAxis, almanac->step0.observerPosition);

    almanac->step7.observerVelocity = almanac->step1.earthVelocity + diurnal_velocity;

    almanac->state = almanac_t::OBSERVER_POSITION_SET;
}

void step8_compute_observed_direction(almanac_t *almanac) {
    if (almanac->state != almanac_t::OBSERVER_POSITION_SET) {
        return;
    }

    if (IS_STAR(almanac->step0.body)) {
        // The star's barycentric position less the observer's: the annual parallax, up to 0.75" for Rigil Kentaurus.
        // The diurnal parallax comes along, far below anything measurable
        const Vector3D line_of_sight =
            almanac->step6.direction * almanac->step6.distance - almanac->step7.observerPosition;

        almanac->step8.distance = norm(line_of_sight);
        almanac->step8.direction = line_of_sight / almanac->step8.distance;
        almanac->step8.angularRadius = 0;

        almanac->state = almanac_t::OBSERVED_DIRECTION_KNOWN;
        return;
    }

    /*
     * The light time of step 3 is from the earth's centre, at the distance of the moment of observation. The light time
     * from the observer differs: up to an earth radius, 21 ms, in which the moon moves some 0.6 km with the earth's
     * orbit, 0.35" at its distance. The body is moved along its barycentric velocity by the difference, which also
     * finishes the light time iteration of step 3: what is left is the radial velocity times the difference over c
     */
    const double centreLightTime = almanac->step2.distance / LIGHTSPEED;
    const double observerLightTime = norm(almanac->step5.position - almanac->step7.observerPosition) / LIGHTSPEED;
    const Vector3D seen = almanac->step5.position + almanac->step5.velocity * (centreLightTime - observerLightTime);
    const Vector3D line_of_sight = seen - almanac->step7.observerPosition;

    almanac->step8.distance = norm(line_of_sight);
    almanac->step8.direction = line_of_sight / almanac->step8.distance;

    double radiusInKM = 0;

    switch ( almanac->step0.body ) {
        case SOLAR_SUN:
            radiusInKM = SUN_RADIUS;
            break;
        case SOLAR_MOON:
            radiusInKM = MOON_RADIUS;
            break;
        default:
            break;
    }

    almanac->step8.angularRadius = asin( radiusInKM / almanac->step8.distance);

    almanac->state = almanac_t::OBSERVED_DIRECTION_KNOWN;
}

void step9_apply_aberration(almanac_t *almanac) {
    if (almanac->state != almanac_t::OBSERVED_DIRECTION_KNOWN) {
        return;
    }

    const Vector3D correction = almanac->step7.observerVelocity / LIGHTSPEED;

    almanac->step9.directionIcrs = unit(almanac->step8.direction + correction);

    almanac->state = almanac_t::ABERRATION_APPLIED;
}

void step10_apply_precession_nutation(almanac_t *almanac) {
    if (almanac->state != almanac_t::ABERRATION_APPLIED) {
        return;
    }

    const Vector3D &direction_in = almanac->step9.directionIcrs;

    almanac->step10.directionOfDate = {
        .x = dot(almanac->step0.equinoxXAxis, direction_in),
        .y = dot(almanac->step0.equatorYAxis, direction_in),
        .z = dot(almanac->step0.celestialPoleZAxis, direction_in)
    };

    almanac->state = almanac_t::PRECESSION_NUTATION_APPLIED;
}

void step11_apply_earth_rotation(almanac_t *almanac) {
    if (almanac->state != almanac_t::PRECESSION_NUTATION_APPLIED) {
        return;
    }

/*
 * Rotates the true-of-date direction into the earth-fixed frame, by GAST about the celestial pole:
 *     x_e =  cos(GAST) x + sin(GAST) y
 *     y_e = -sin(GAST) x + cos(GAST) y
 *     z_e =  z
 * The result is the body's geographic position as a geocentric location: latitude asin(z_e), east longitude
 * atan2(y_e, x_e). As each almanac carries its own time, sights taken at different times map to the same,
 * earth-fixed frame.
 *
 * Polar motion is ignored (~10 m). GAST depends on UT1, so UT1 - UTC goes straight into longitude.
 */
    const double cos_gast = cos(almanac->step0.angleGAST);
    const double sin_gast = sin(almanac->step0.angleGAST);
    const Vector3D &direction_in = almanac->step10.directionOfDate;

    almanac->step11.groundLocation = {
        .x = cos_gast * direction_in.x + sin_gast * direction_in.y,
        .y = -sin_gast * direction_in.x + cos_gast * direction_in.y,
        .z = direction_in.z
    };

    almanac->state = almanac_t::COMPLETE;
}


double horizon_dip(const double heightOfEye, const double terrestrialRefractionCoefficient) {
    const double effective_earth_radius = AVERAGE_EARTH_RADIUS / (1 - terrestrialRefractionCoefficient);

    return atan2(sqrt(2 * effective_earth_radius * heightOfEye + heightOfEye * heightOfEye), effective_earth_radius);
}

double refraction_at_apparent_altitude(const double apparentAltitude) {
    const double h = rad2deg(apparentAltitude);

    // Degrees throughout, as Bennett gives it
    const double RInMinutes = 1 / tan(deg2rad(h + REFRACTION_BENNETT_NOMINATOR / (h + REFRACTION_BENNETT_DENOMINATOR)));
    const double RinRadians = deg2rad(RInMinutes / 60);
    const double temperatureAndPressureScaling =
        (REFRACTION_DEFAULT_PRESSURE / REFRACTION_BENNETT_PRESSURE_REFERENCE) *
        (REFRACTION_BENNETT_TEMPERATURE_REFERENCE / REFRACTION_DEFAULT_TEMPERATURE);

    return RinRadians * temperatureAndPressureScaling;
}


void step0_set_measurements(
    observation_t *observation,
    const uint8_t body, const timepoint_t timepoint, const double sight, const limb_t limb,
    const double index_compensation, const double height_of_eye) {

    if (observation->state != observation_t::NEW) {
        return;
    }

    if (!(sight >= 0 && sight <= deg2rad(120))) {
        LOG_ERROR("ER0410", "Sight is implausible");
        observation->failure = observation_t::IMPLAUSIBLE_ENTRY;
        observation->state = observation_t::ERROR;
        return;
    }

    if (!(height_of_eye >= 0 && height_of_eye < 20000)) {
        LOG_ERROR("ER0411", "Height of eye is implausible");
        observation->failure = observation_t::IMPLAUSIBLE_ENTRY;
        observation->state = observation_t::ERROR;
        return;
    }

    if (!(limb >= -1 && limb <= 1)) {
        LOG_ERROR("ER0412", "Limb is out of range");
        observation->failure = observation_t::IMPLAUSIBLE_ENTRY;
        observation->state = observation_t::ERROR;
        return;
    }

    if (!(index_compensation > deg2rad(-1) && index_compensation < deg2rad(1))) {
        LOG_ERROR("ER0413", "Index compensation is implausible");
        observation->failure = observation_t::IMPLAUSIBLE_ENTRY;
        observation->state = observation_t::ERROR;
        return;
    }

    if (!(STANDARD_ATMOSPHERE_REFRACTION_COEFFICIENT >= 0 && STANDARD_ATMOSPHERE_REFRACTION_COEFFICIENT < 1)) {
        LOG_ERROR("ER0414", "Atmospheric refraction constant is wrong");
        observation->failure = observation_t::IMPLAUSIBLE_ENTRY;
        observation->state = observation_t::ERROR;
        return;
    }


    observation->step0.timepoint = timepoint;
    observation->step0.body = body;
    observation->step0.rawSight = sight;
    observation->step0.limb = limb;
    observation->step0.indexCompensation = index_compensation;
    observation->step0.heightOfEye = height_of_eye;
    observation->step0.terrestrialRefractionCoefficient = STANDARD_ATMOSPHERE_REFRACTION_COEFFICIENT;

    // Stationary, until a fix calculation gives it a run
    observation->step0.runCourse = 0;
    observation->step0.runDistance = 0;

    // Starting geocentrically
    observation->step0.observerLocation = { .x = 0, .y = 0, .z = 0 };

    observation->state = observation_t::MEASUREMENTS_SET;
}

void step1_compute_almanac(observation_t *observation) {
    if (observation->state != observation_t::MEASUREMENTS_SET) {
        return;
    }

    step0_set_time_body(
        &observation->step1.almanac,
        observation->step0.timepoint,
        observation->step0.body,
        { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length; i++) {
        calculate_sky_position.bullets[i](&observation->step1.almanac);
        if (observation->step1.almanac.state == almanac_t::ERROR) {
            LOG_ERROR("ER0415", "Error calculating almanac for sight");
            observation->failure = observation_t::NO_ALMANAC;
            observation->state = observation_t::ERROR;
            return;
        }
    }

    if (observation->step1.almanac.state != almanac_t::COMPLETE) {
        observation->failure = observation_t::NO_ALMANAC;
        observation->state = observation_t::ERROR;
        return;
    }

    observation->state = observation_t::ALMANAC_COMPUTED;
}

void step2_correct_instrument_error(observation_t *observation) {
    if (observation->state != observation_t::ALMANAC_COMPUTED) {
        return;
    }

    observation->step2.instrumentErrorCorrectedSight = observation->step0.rawSight + observation->step0.indexCompensation;

    observation->state = observation_t::INSTRUMENT_CORRECTION_APPLIED;
}

void step3_convert_to_astronomical_horizon(observation_t *observation) {
    if (observation->state != observation_t::INSTRUMENT_CORRECTION_APPLIED) {
        return;
    }

    observation->step3.dip =
        horizon_dip(observation->step0.heightOfEye, observation->step0.terrestrialRefractionCoefficient);

    observation->step3.astronomicalHorizonAltitude =
        observation->step2.instrumentErrorCorrectedSight - observation->step3.dip;

    if (!(observation->step3.astronomicalHorizonAltitude > deg2rad(1))) {
        LOG_ERROR("ER0416", "Sight too low to process");
        observation->failure = observation_t::TOO_LOW;
        observation->state = observation_t::ERROR;
        return;
    }

    observation->state = observation_t::ASTRONOMICAL_HORIZON_CONVERSION_APPLIED;
}

void step4_compensate_refraction(observation_t *observation) {
    if (observation->state != observation_t::ASTRONOMICAL_HORIZON_CONVERSION_APPLIED) {
        return;
    }

    observation->step4.refraction = refraction_at_apparent_altitude(observation->step3.astronomicalHorizonAltitude);
    observation->step4.unrefractedAltitude = observation->step3.astronomicalHorizonAltitude - observation->step4.refraction;

    observation->state = observation_t::REFRACTION_APPLIED;
}

void step5_apply_limb(observation_t *observation) {
    if (observation->state != observation_t::REFRACTION_APPLIED) {
        return;
    }

    observation->step5.bodyCenterAltitude =
        observation->step4.unrefractedAltitude -
        observation->step0.limb * observation->step1.almanac.step8.angularRadius;

    observation->state = observation_t::BODY_RADIUS_APPLIED;
}

void step6_convert_to_geocentric_altitude(observation_t *observation) {
    if (observation->state != observation_t::BODY_RADIUS_APPLIED) {
        return;
    }

/*
 * The body center altitude is measured against the geodetic horizon (perpendicular to the plumb line). This step
 * re-expresses it against the geocentric horizon (perpendicular to the geocentric location).
 *
 * In the geodetic horizon frame (east, north, up) the body direction is
 *     d = (cos h sin A, cos h cos A, sin h)
 * The geodetic and geocentric locations differ by the vertical deflection delta, in the meridian plane, with the
 * geocentric location tilted towards the equator. Hence, in the same frame, the geocentric location is
 *     l = (0, -s sin delta, cos delta),  s = sign of the geodetic latitude
 * and the geocentric altitude is
 *     asin(d . l) = asin(sin h cos delta - s sin delta cos h cos A)
 * This is exact, not an approximation in delta.
 *
 * On the geocentric first pass (observer position is a true zero vector), or when the azimuth is undefined
 * (at a pole, where the deflection is zero anyway), the altitude is passed on unchanged.
 */
    const almanac_t &almanac = observation->step1.almanac;
    const double h = observation->step5.bodyCenterAltitude;

    const bool is_geocentric_pass =
        almanac.step0.observerPosition.x == 0 &&
        almanac.step0.observerPosition.y == 0 &&
        almanac.step0.observerPosition.z == 0;

    if (is_geocentric_pass || isnan(almanac.step0.trueAzimuth)) {
        observation->step6.geocentricAltitude = h;
        observation->state = observation_t::CONVERTED_TO_GEOCENTRIC;
        return;
    }

    const double delta = almanac.step0.verticalDeflection;
    const double azimuth = almanac.step0.trueAzimuth;
    const double latitude_sign = almanac.step0.geodeticLocation.z < 0 ? -1.0 : 1.0;

    const double sine_altitude =
        sin(h) * cos(delta) - latitude_sign * sin(delta) * cos(h) * cos(azimuth);

    observation->step6.geocentricAltitude = asin(clamp_unit(sine_altitude));

    observation->state = observation_t::CONVERTED_TO_GEOCENTRIC;
}

void step7_compute_zenith_angle(observation_t *observation) {
    if (observation->state != observation_t::CONVERTED_TO_GEOCENTRIC) {
        return;
    }

    // Zenith distance: the radius, on the unit sphere, of the circle of equal altitude around the body's direction
    observation->step7.zenithAngle = M_PI / 2 - observation->step6.geocentricAltitude;

    observation->state = observation_t::ZENITH_ANGLE_KNOWN;
}

void step8_advance_to_fix(observation_t *observation) {
    if (observation->state != observation_t::ZENITH_ANGLE_KNOWN) {
        return;
    }

/*
 * A running fix: the observer sailed on from where the sight was taken, along the rhumb line of the run, to where the
 * fix is. The circle of position moves with the observer. The rotation that carries the observer's location at the
 * sight onto the one at the fix carries the circle along: it carries the ground position, and the zenith angle stays.
 * The rotation is the shortest one, about the normal of the two locations. Its twist against the rhumb line turns the
 * circle about the fix itself, which does not move the line of position there.
 *
 * Without a run, and on the geocentric pass, where there is no location to sail from, the ground position stays.
 */
    const Vector3D &ground = observation->step1.almanac.step11.groundLocation;
    const Vector3D &atSight = observation->step0.observerLocation;
    const bool stationary = observation->step0.runDistance == 0 || norm(atSight) == 0;

    observation->step8.groundLocation = ground;

    if (stationary) {
        observation->state = observation_t::COMPLETE;
        return;
    }

    position_coords atFix;
    const bool reached = loxodrome_destination(position_at_location(atSight),
                                               rad2deg(observation->step0.runCourse),
                                               observation->step0.runDistance, &atFix);

    if (!reached) {
        LOG_ERROR("ER0464", "The run from the sight to the fix reaches a pole");
        observation->failure = observation_t::RUN_REACHES_POLE;
        observation->state = observation_t::ERROR;
        return;
    }

    observation->step8.groundLocation = rotate_onto(ground, unit(atSight), atFix.location);

    observation->state = observation_t::COMPLETE;
}

