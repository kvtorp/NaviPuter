//
// Created by kvtor on 01/11/2026.
//

#include <vector.h>
#include "stars_base.h"
#include "stars_persistence.h"
#include "stars_calc.h"
#include <erfa.h>

#include "angles.h"
#include <logging.h>


static timepoint_t now;

void save_now() {
    Persistence.setYear(now.year);
    Persistence.setMonth(now.month);
    Persistence.setDay(now.day);
    Persistence.setHour(now.hour);
    Persistence.setMinute(now.minute);
    Persistence.setSecond(now.second);

    Persistence.saveRecord();
}

void set_now(timepoint_t n) {
    now = n;
    save_now();
}

timepoint_t get_now() {
    return now;
}

void load_now() {
    if (Persistence.getState() != RecordState::Synced) {
        return;
    }

    now.year = Persistence.getYear();
    now.month = Persistence.getMonth();
    now.day = Persistence.getDay();
    now.hour = Persistence.getHour();
    now.minute = Persistence.getMinute();
    now.second = Persistence.getSecond();
}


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


bool load_solar_system_coefficients(uint8_t body, timepoint_t timepoint, coefficient_set_t *coefficients) {
    coefficient_result result = {};

    solarSystemEphemeris.getCoefficients(body, timepoint, &result);

    *coefficients = result.coefficients;

    return result.state == RecordState::Synced;
}


bool get_star_vector(const uint8_t star, timepoint_t timepoint, Vector3D *direction, double *distance) {
    position_result first = {};
    position_result last = {};

    starPositions.begin();

    first = starPositions.getPosition(star, timepoint.year);
    last = starPositions.getPosition(star, timepoint.year + 1);

    starPositions.end();

    if (first.state != RecordState::Synced || last.state != RecordState::Synced) {
        return false;
    }

    *distance = first.distance;
    *direction = unit((13 - timepoint.month) * first.direction + (timepoint.month - 1) * last.direction);

    return true;
}

static inline double clamp_unit(double value) {
    if (value < -1.0) return -1.0;
    if (value >  1.0) return  1.0;
    return value;
}

bool compute_intercepts(
    const observation_t *leftBody,
    const observation_t *rightBody,
    Vector3D *intercept,
    Vector3D *inverseIntercept,
    double *separationAngle,
    double *azimuthDifference) {

/*
 * Calculation:
 * Given two directions to observed bodies, as well as the zenith angle to each:
 * 1. Calculate the planes that each direction is normal to, with distance from origin so that the intersection
 * with the unit sphere is exactly the points where the observed zenith angle holds true
 * 2. Calculate the line of intersection of the two planes
 * 3. Calculate the intersection points of that line with the unit sphere, these are the intercepts, position estimates
 * 4. If an observer faces the smallest angle between the two observed bodies, and has the leftBody on his left hand side
 * and the rightBody on his right hand, intercept will be the estimate for his location, while inverseIntercept
 * will be the outlier position. If this ordering is not observed/unknown, both intercepts will be valid position estimates
 * 5. The pair of bodies must be in general position: Not too close (more than 20 degrees), and providing two intercepts
 * that are at a distance of at least 1000 nm, which translates to a z_squared check: z_squared < 0.021
 * Zero-intercept and single-intercept pairs are rejected
 * 6. The lines of position must cross well: the azimuth difference at the intercept must be between 20 and 160
 * degrees. Near-parallel lines amplify any altitude error (the first-pass Moon parallax in particular) along the
 * line of position
 *
 * separationAngle and azimuthDifference are filled in as far as the calculation gets, for logging a rejection;
 * azimuthDifference is left untouched if the pair is rejected before it is computed.
 *
 * Returns value: if both sight reductions are complete, and two distinct, well-conditioned solutions exist.
 */
    if (leftBody->state != observation_t::COMPLETE || rightBody->state != observation_t::COMPLETE) {
        return false;
    }

    const Vector3D leftDirection = leftBody->step1.almanac.step11.groundLocation;
    const Vector3D rightDirection = rightBody->step1.almanac.step11.groundLocation;

    const double axis_dot = clamp_unit(dot(leftDirection, rightDirection));
    *separationAngle = acos(axis_dot);

    /* Reject shallow central angles where sin(angle) is too small for accurate intercepts */
    if (*separationAngle <= deg2rad(20.0)) {
        return false;
    }

    const double separation_angle_sine = sin(*separationAngle);

    /* Orthonormal basis: basis_z is unit cross product of first_unit and second_unit */
    const Vector3D ortho_raw = rightDirection - axis_dot * leftDirection;
    const Vector3D basis_y = ortho_raw / separation_angle_sine;
    const Vector3D basis_z = cross(leftDirection, basis_y);

    const double cos_right = cos(rightBody->step7.zenithAngle);

    const double coord_x = cos(leftBody->step7.zenithAngle);
    const double coord_y = (cos_right - axis_dot * coord_x) / separation_angle_sine;

    const double z_squared = 1.0 - coord_x * coord_x - coord_y * coord_y;

    if (z_squared <= 0.021) {
        return false;
    }

    const Vector3D xy_component = leftDirection * coord_x + basis_y * coord_y;
    const Vector3D z_component = basis_z * sqrt(z_squared);

    const Vector3D candidate = xy_component - z_component;

    /*
     * Azimuth difference at the intercept: the angle between the two body directions projected onto the tangent
     * plane. The inverse intercept is the mirror image across the plane of the two bodies, so it has the same angle.
     * Written as a negated range check, so that a NaN (a body in the zenith) is rejected too.
     */
    const Vector3D left_tangent = unit(leftDirection - dot(leftDirection, candidate) * candidate);
    const Vector3D right_tangent = unit(rightDirection - dot(rightDirection, candidate) * candidate);
    *azimuthDifference = acos(clamp_unit(dot(left_tangent, right_tangent)));

    if (!(*azimuthDifference > deg2rad(20.0) && *azimuthDifference < deg2rad(160.0))) {
        return false;
    }

    *inverseIntercept = xy_component + z_component;
    *intercept = candidate;

    return true;
}


// Working storage for compute_intercept_list: each holds a full almanac, too much for the stack
static observation_t leftObservation;
static observation_t rightObservation;

// Geodetic latitude and longitude, in degrees, of the surface point at an Earth-fixed geocentric location
static position_coords location_to_geodetic(const Vector3D &location) {
    const double horizontal = sqrt(location.x * location.x + location.y * location.y);
    // On the ellipsoid, tan(geodetic) = tan(geocentric) / (1 - f)^2
    const double geodetic_latitude =
        atan2(location.z, (1 - WGS84_FLATTENING) * (1 - WGS84_FLATTENING) * horizontal);

    position_coords result;
    result.latitude = rad2deg(geodetic_latitude);
    result.longitude = rad2deg(atan2(location.y, location.x));

    return result;
}

static void log_intercept(const uint32_t number, const Vector3D &intercept) {
    const double horizontal = sqrt(intercept.x * intercept.x + intercept.y * intercept.y);
    const double geocentric_latitude = atan2(intercept.z, horizontal);
    const position_coords geodetic = location_to_geodetic(intercept);

    LOG_STATUS("Intercept %lu: latitude %.6f geodetic, %.6f geocentric, longitude %.6f",
               (unsigned long) number, geodetic.latitude, rad2deg(geocentric_latitude), geodetic.longitude);
}

static bool wrap_compute_intercept_list(uint32_t *interceptCount) {
    const uint32_t observationCount = observationList.getObservationCount();

    for (uint32_t left = 0; left < observationCount; left++) {
        if (!observationList.getObservation(left, &leftObservation)) {
            LOG_ERROR("ER0417", "Observation %lu could not be read for intercepts", (unsigned long) left);
            return false;
        }

        for (uint32_t right = left + 1; right < observationCount; right++) {
            if (!observationList.getObservation(right, &rightObservation)) {
                LOG_ERROR("ER0418", "Observation %lu could not be read for intercepts", (unsigned long) right);
                return false;
            }

            Vector3D intercept;
            Vector3D inverseIntercept;
            double separationAngle = 0;
            double azimuthDifference = 0;

            if (!compute_intercepts(&leftObservation, &rightObservation, &intercept, &inverseIntercept,
                                    &separationAngle, &azimuthDifference)) {
                // Not an error: the pair is too close, crosses badly, or is otherwise badly conditioned
                LOG_STATUS("Observations %lu and %lu rejected, separation %.1f degrees, azimuth difference %.1f degrees",
                           (unsigned long) left, (unsigned long) right, rad2deg(separationAngle),
                           rad2deg(azimuthDifference));
                continue;
            }

            uint32_t number = 0;

            if (!interceptList.addIntercept(left, right, intercept, &number)) {
                LOG_ERROR("ER0419", "Intercept could not be saved");
                return false;
            }

            log_intercept(number, intercept);

            if (!interceptList.addIntercept(left, right, inverseIntercept, &number)) {
                LOG_ERROR("ER0420", "Inverse intercept could not be saved");
                return false;
            }

            log_intercept(number, inverseIntercept);

            *interceptCount += 2;
        }
    }

    return true;
}

bool compute_intercept_list(uint32_t *interceptCount) {

/*
 * Takes all stored observations pairwise, computes both intercepts of every pair with compute_intercepts, and
 * stores them in a newly created intercept list. As the left/right order of the bodies is not known, the
 * intercept and the inverse intercept are both stored, and both are in use.
 * Pairs rejected by compute_intercepts are skipped.
 *
 * Return value: false if the list could not be created, or an observation could not be read or an intercept
 * could not be saved. interceptCount holds the number of intercepts stored, also on failure.
 */
    *interceptCount = 0;

    if (!interceptList.create()) {
        LOG_ERROR("ER0421", "Intercept list could not be created");
        return false;
    }

    observationList.begin();
    const bool result = wrap_compute_intercept_list(interceptCount);
    observationList.end();
    interceptList.end();

    return result;
}


// 1000 nm as a distance on the unit sphere. Compared against the chord, not the arc: a rough filter needs no more
static constexpr double INLIER_RADIUS = 1000.0 * 1852.0 / AVERAGE_EARTH_RADIUS;

// Counts the intercepts, other than the candidate itself, within INLIER_RADIUS of the candidate
static bool wrap_count_neighbours(const uint32_t candidate, const uint32_t interceptCount, uint32_t *neighbours) {
    Vector3D centre;
    Vector3D other;

    *neighbours = 0;

    if (!interceptList.getIntercept(candidate, &centre)) {
        LOG_ERROR("ER0422", "Intercept %lu could not be read as candidate", (unsigned long) candidate);
        return false;
    }

    for (uint32_t number = 0; number < interceptCount; number++) {
        if (!interceptList.getIntercept(number, &other)) {
            LOG_ERROR("ER0423", "Intercept %lu could not be read as neighbour", (unsigned long) number);
            return false;
        }

        *neighbours += (number != candidate && norm(other - centre) <= INLIER_RADIUS) ? 1 : 0;
    }

    return true;
}

// Finds the first intercept with the most neighbours
static bool wrap_find_best_intercept(const uint32_t interceptCount, uint32_t *best, uint32_t *bestNeighbours) {
    *best = 0;
    *bestNeighbours = 0;

    for (uint32_t candidate = 0; candidate < interceptCount; candidate++) {
        uint32_t neighbours = 0;

        if (!wrap_count_neighbours(candidate, interceptCount, &neighbours)) {
            LOG_ERROR("ER0424", "Neighbours of intercept %lu could not be counted", (unsigned long) candidate);
            return false;
        }

        // Strictly more, so the first of equals is kept
        if (neighbours > *bestNeighbours) {
            *best = candidate;
            *bestNeighbours = neighbours;
        }
    }

    return true;
}

// Marks the intercepts within INLIER_RADIUS of the best one, itself included, as in use, all others as not in use,
// and sums the inliers
static bool wrap_mark_inliers(const uint32_t best, const uint32_t interceptCount, Vector3D *sum, uint32_t *inlierCount) {
    Vector3D centre;
    Vector3D other;

    *sum = { .x = 0, .y = 0, .z = 0 };
    *inlierCount = 0;

    if (!interceptList.getIntercept(best, &centre)) {
        LOG_ERROR("ER0425", "Best intercept %lu could not be read", (unsigned long) best);
        return false;
    }

    for (uint32_t number = 0; number < interceptCount; number++) {
        if (!interceptList.getIntercept(number, &other)) {
            LOG_ERROR("ER0426", "Intercept %lu could not be read for marking", (unsigned long) number);
            return false;
        }

        const bool inlier = norm(other - centre) <= INLIER_RADIUS;

        if (!interceptList.setInUse(number, inlier)) {
            LOG_ERROR("ER0427", "Intercept %lu could not be marked", (unsigned long) number);
            return false;
        }

        *sum += inlier ? other : Vector3D{ .x = 0, .y = 0, .z = 0 };
        *inlierCount += inlier ? 1 : 0;
    }

    return true;
}

static bool wrap_compute_inlier_origin(position_coords *origin, uint32_t *inlierCount) {
    const uint32_t interceptCount = interceptList.getInterceptCount();

    if (interceptCount == 0) {
        LOG_STATUS("No intercepts, no origin computed");
        return true;
    }

    uint32_t best = 0;
    uint32_t bestNeighbours = 0;

    if (!wrap_find_best_intercept(interceptCount, &best, &bestNeighbours)) {
        LOG_ERROR("ER0428", "Best intercept could not be found");
        return false;
    }

    Vector3D sum;

    if (!wrap_mark_inliers(best, interceptCount, &sum, inlierCount)) {
        LOG_ERROR("ER0429", "Inliers could not be marked");
        return false;
    }

    const Vector3D location = unit(sum);
    uint32_t fixNumber = 0;

    if (!fixList.addFix(*inlierCount, location, &fixNumber)) {
        LOG_ERROR("ER0431", "Fix could not be saved");
        return false;
    }

    *origin = location_to_geodetic(location);

    LOG_STATUS("Intercept %lu has most inliers, %lu of %lu; mean latitude %.6f geodetic, longitude %.6f",
               (unsigned long) best, (unsigned long) *inlierCount, (unsigned long) interceptCount,
               origin->latitude, origin->longitude);

    return true;
}

// Whether any intercept in use was made from the observation
static bool wrap_is_observation_used(const uint32_t observation, const uint32_t interceptCount, bool *used) {
    *used = false;

    for (uint32_t number = 0; number < interceptCount; number++) {
        uint32_t left = 0;
        uint32_t right = 0;
        bool inUse = false;

        if (!interceptList.getUsage(number, &left, &right, &inUse)) {
            LOG_ERROR("ER0433", "Usage of intercept %lu could not be read", (unsigned long) number);
            return false;
        }

        *used = *used || (inUse && (left == observation || right == observation));
    }

    return true;
}

static bool wrap_mark_inaccurate_observations(uint32_t *inaccurateCount) {
    const uint32_t observationCount = observationList.getObservationCount();
    const uint32_t interceptCount = interceptList.getInterceptCount();

    for (uint32_t number = 0; number < observationCount; number++) {
        if (!observationList.getObservation(number, &leftObservation)) {
            LOG_ERROR("ER0434", "Observation %lu could not be read for the inlier check", (unsigned long) number);
            return false;
        }

        // Only complete observations took part in the calculation
        if (leftObservation.state != observation_t::COMPLETE) {
            continue;
        }

        bool used = false;

        if (!wrap_is_observation_used(number, interceptCount, &used)) {
            LOG_ERROR("ER0435", "Inlier use of observation %lu could not be checked", (unsigned long) number);
            return false;
        }

        if (used) {
            continue;
        }

        LOG_ERROR("ER0436", "Observation %lu is not in any inlier intercept: %s, sight %.4f degrees, limb %d",
                  (unsigned long) (number + 1), starNames.getName(leftObservation.step0.body).buffer,
                  rad2deg(leftObservation.step0.rawSight), (int) leftObservation.step0.limb);

        leftObservation.state = observation_t::INACCURATE;

        if (!observationList.setObservation(number, &leftObservation)) {
            LOG_ERROR("ER0437", "Observation %lu could not be marked inaccurate", (unsigned long) number);
            return false;
        }

        (*inaccurateCount)++;
    }

    return true;
}

bool mark_inaccurate_observations(uint32_t *inaccurateCount) {

/*
 * Marks every complete observation that no intercept in use was made from as INACCURATE, and logs it as an error:
 * either its intercepts were all outliers, or every pair it was in was rejected, so it was of no use. Both point
 * to a misread sight or a misidentified body. INACCURATE observations take no part in later calculations.
 * To be run after compute_inlier_origin has marked the intercepts in use.
 *
 * Return value: false if a list could not be read or an observation could not be updated. inaccurateCount holds
 * the number of observations marked, also on failure.
 */
    *inaccurateCount = 0;

    if (!interceptList.begin()) {
        LOG_ERROR("ER0438", "Intercept list could not be opened for the inlier check");
        return false;
    }

    observationList.begin();
    const bool result = wrap_mark_inaccurate_observations(inaccurateCount);
    observationList.end();
    interceptList.end();

    return result;
}

bool compute_inlier_origin(position_coords *origin, uint32_t *inlierCount) {

/*
 * Rough inlier filter over the stored intercepts, the starting point for iteration:
 * 1. For every intercept, count the other intercepts within 1000 nm (chord length on the unit sphere)
 * 2. Take the first intercept with the most of these neighbours
 * 3. The inliers are the intercepts within 1000 nm of it, itself included. They are marked in use, all others not
 * 4. The origin is the normalised mean of the inliers, as a geocentric location, converted to geodetic coordinates
 * 5. The fix list is recreated, and the geocentric location is stored in it as fix 0; iterations append to it
 *
 * Return value: false if the intercept list could not be read or marked, or the fix could not be stored; origin is
 * then untouched. With no intercepts, true is returned with inlierCount 0, origin untouched and the fix list empty.
 */
    *inlierCount = 0;

    if (!fixList.create()) {
        LOG_ERROR("ER0432", "Fix list could not be created");
        return false;
    }

    if (!interceptList.begin()) {
        LOG_ERROR("ER0430", "Intercept list could not be opened");
        fixList.end();
        return false;
    }

    const bool result = wrap_compute_inlier_origin(origin, inlierCount);
    interceptList.end();
    fixList.end();

    return result;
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
    const double a = WGS84_EQUATORIAL_RADIUS;
    const double b = WGS84_POLAR_RADIUS;
    const double radius = a * b / sqrt(b * b * (location.x * location.x + location.y * location.y) +
                                       a * a * location.z * location.z);

    const Vector3D surface_point = radius * location;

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

    const Vector3D geodetic_location = unit(Vector3D{
        .x = surface_point.x / (a * a),
        .y = surface_point.y / (a * a),
        .z = surface_point.z / (b * b)
    });

    // atan2 keeps precision for these small angles
    almanac->step0.geodeticLocation = geodetic_location;
    almanac->step0.verticalDeflection =
        atan2(norm(cross(geodetic_location, location)), dot(geodetic_location, location));

    const Vector3D pole = { .x = 0, .y = 0, .z = 1 };
    const Vector3D north_raw = pole - dot(pole, geodetic_location) * geodetic_location;
    const double north_length = norm(north_raw);

    if (north_length < 1e-12) {
        almanac->step0.trueAzimuth = NAN;
        return true;
    }

    const Vector3D north = north_raw / north_length;
    const Vector3D east = cross(north, geodetic_location);

    const Vector3D &direction = almanac->step11.groundLocation;
    double azimuth = atan2(dot(direction, east), dot(direction, north));

    if (azimuth < 0) {
        azimuth += 2 * M_PI;
    }

    almanac->step0.trueAzimuth = azimuth;

    return true;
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

    double precessionNutation[3][3] = {};

    eraPnm06a(almanac->step0.timepoint.julianDay, almanac->step0.timepoint.julianDateFraction + TIME_TT_UTC_DIFFERENCE_JD, precessionNutation);

    almanac->step0.equinoxXAxis = { .x = precessionNutation[0][0], .y = precessionNutation[0][1], .z = precessionNutation[0][2] };
    almanac->step0.equatorYAxis = { .x = precessionNutation[1][0], .y = precessionNutation[1][1], .z = precessionNutation[1][2] };
    almanac->step0.celestialPoleZAxis = { .x = precessionNutation[2][0], .y = precessionNutation[2][1], .z = precessionNutation[2][2] };

    almanac->step0.angleGAST = eraGst06(
        almanac->step0.timepoint.julianDay, almanac->step0.timepoint.julianDateFraction + TIME_UT1_UTC_DIFFERENCE,
        almanac->step0.timepoint.julianDay, almanac->step0.timepoint.julianDateFraction + TIME_TT_UTC_DIFFERENCE_JD,
        precessionNutation);

    almanac->state = almanac_t::TIME_BODY_SET;
}

void step1_compute_earth(almanac_t *almanac) {

    if (almanac->state != almanac_t::TIME_BODY_SET) {
        return;
    }

    almanac->state = almanac_t::ERROR;

    solarSystemEphemeris.begin();

    const bool beam_coefficients_loaded = load_solar_system_coefficients(
        SOLAR_BEAM,
        almanac->step0.timepoint,
        &almanac->step1.beam);

    if (!beam_coefficients_loaded) {
        almanac->reason = almanac_t::FILE_ERROR;
        LOG_ERROR("ER0404", "No coefficients for BEAM");
        return;
    }

    const bool earth_coefficients_loaded = load_solar_system_coefficients(
        SOLAR_EARTH,
        almanac->step0.timepoint,
        &almanac->step1.earth);

    if (!earth_coefficients_loaded) {
        almanac->reason = almanac_t::FILE_ERROR;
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

    const bool body_coefficients_loaded = load_solar_system_coefficients(
        almanac->step0.body,
        almanac->step0.timepoint,
        &almanac->step2.body);

    if (!body_coefficients_loaded) {
        almanac->reason = almanac_t::FILE_ERROR;
        LOG_ERROR("ER0406", "No coefficients for body");
        return;
    }

    if (NEEDS_BEAM(almanac->step0.body)) {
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
    bool beam_coefficients_loaded = false;

    if (NEEDS_BEAM(almanac->step0.body)) {
        beam_coefficients_loaded = load_solar_system_coefficients(
            SOLAR_BEAM,
            almanac->step3.timepoint,
            &almanac->step4.beam);
    } else {
        almanac->step4.beam = coefficient_set_t{};
        beam_coefficients_loaded = true;
    }

    if (!beam_coefficients_loaded) {
        almanac->reason = almanac_t::FILE_ERROR;
        LOG_ERROR("ER0407", "No coefficients for BEAM, light time");
        return;
    }

    const bool body_coefficients_loaded = load_solar_system_coefficients(
        almanac->step0.body,
        almanac->step3.timepoint,
        &almanac->step4.body);

    if (!body_coefficients_loaded) {
        almanac->reason = almanac_t::FILE_ERROR;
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
    Vector3D V = {.x = 0, .y = 0, .z = 0};

    get_solar_vectors(
        almanac->step3.timepoint.chebyshevTime,
        almanac->step4.beam,
        &A, &V);
    get_solar_vectors(
        almanac->step3.timepoint.chebyshevTime,
        almanac->step4.body,
        &B, &V);

    almanac->step5.position = A + B;

    almanac->state = almanac_t::BODY_LOCATED;
}

void step6_compute_star_direction(almanac_t *almanac) {
    if (almanac->state != almanac_t::BODY_IS_STAR) {
        return;
    }

    almanac->state = almanac_t::ERROR;

    const bool star_loaded = get_star_vector(
        almanac->step0.body,
        almanac->step0.timepoint,
        &almanac->step6.direction, &almanac->step6.distance);

    if (!star_loaded) {
        almanac->reason = almanac_t::FILE_ERROR;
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
        // Stellar parallax from the observer's position is negligible
        almanac->step8.direction = almanac->step6.direction;
        almanac->step8.distance = almanac->step6.distance;
        almanac->step8.angularRadius = 0;

        almanac->state = almanac_t::OBSERVED_DIRECTION_KNOWN;
        return;
    }

    const Vector3D line_of_sight = almanac->step5.position - almanac->step7.observerPosition;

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


void step0_set_measurements(
    observation_t *observation,
    const uint8_t body, const timepoint_t timepoint, const double sight, const limb_t limb,
    const double index_compensation, const double height_of_eye) {

    if (observation->state != observation_t::NEW) {
        return;
    }

    if (!(sight >= 0 && sight <= deg2rad(120))) {
        LOG_ERROR("ER0410", "Sight is implausible");
        observation->state = observation_t::ERROR;
        return;
    }

    if (!(height_of_eye >= 0 && height_of_eye < 20000)) {
        LOG_ERROR("ER0411", "Height of eye is implausible");
        observation->state = observation_t::ERROR;
        return;
    }

    if (!(limb >= -1 && limb <= 1)) {
        LOG_ERROR("ER0412", "Limb is out of range");
        observation->state = observation_t::ERROR;
        return;
    }

    if (!(index_compensation > deg2rad(-1) && index_compensation < deg2rad(1))) {
        LOG_ERROR("ER0413", "Index compensation is implausible");
        observation->state = observation_t::ERROR;
        return;
    }

    if (!(STANDARD_ATMOSPHERE_REFRACTION_COEFFICIENT >= 0 && STANDARD_ATMOSPHERE_REFRACTION_COEFFICIENT < 1)) {
        LOG_ERROR("ER0414", "Atmospheric refraction constant is wrong");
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
            observation->state = observation_t::ERROR;
            return;
        }
    }

    if (observation->step1.almanac.state != almanac_t::COMPLETE) {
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

    const double height_of_eye = observation->step0.heightOfEye;
    const double effective_earth_radius = AVERAGE_EARTH_RADIUS / (1 - observation->step0.terrestrialRefractionCoefficient);

    observation->step3.dip =
        atan2(
            sqrt( 2 * effective_earth_radius * height_of_eye + height_of_eye * height_of_eye),
            effective_earth_radius);

    observation->step3.astronomicalHorizonAltitude =
        observation->step2.instrumentErrorCorrectedSight - observation->step3.dip;

    if (!(observation->step3.astronomicalHorizonAltitude > deg2rad(1))) {
        LOG_ERROR("ER0416", "Sight too low to process");
        observation->state = observation_t::ERROR;
        return;
    }

    observation->state = observation_t::ASTRONOMICAL_HORIZON_CONVERSION_APPLIED;
}

void step4_compensate_refraction(observation_t *observation) {
    if (observation->state != observation_t::ASTRONOMICAL_HORIZON_CONVERSION_APPLIED) {
        return;
    }

    const double h = observation->step3.astronomicalHorizonAltitude;

    const double RInMinutes = 1 / tan(h + REFRACTION_BENNETT_NOMINATOR / (h + REFRACTION_BENNETT_DENOMINATOR ));
    const double RinRadians = deg2rad(RInMinutes / 60);
    const double temperatureAndPressureScaling =
        (REFRACTION_DEFAULT_PRESSURE / REFRACTION_BENNETT_PRESSURE_REFERENCE) *
        (REFRACTION_BENNETT_TEMPERATURE_REFERENCE / REFRACTION_DEFAULT_TEMPERATURE);

    observation->step4.refraction = RinRadians * temperatureAndPressureScaling;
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

    observation->state = observation_t::COMPLETE;
}

