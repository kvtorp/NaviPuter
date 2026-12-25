//
// The almanac and the sight reduction, as state machines run step by step, and the intercepts of two sights
//

#ifndef NAVIPUTER_STARS_CALC_H
#define NAVIPUTER_STARS_CALC_H

#include <stars_types.h>


/*
 * The Julian day number of a date: the Julian day that begins at the date's noon, as the almanac's julianDay counts
 * them (compute_julian_date), and the planets' records: the record of a day runs from noon to noon. NaviMeris starts
 * a span on the day number of its first date (jplephem's compute_julian_day)
 */
uint32_t julian_day_number(uint32_t year, uint32_t month, uint32_t day);

// The date at whose noon a Julian day number begins
void calendar_date_of(uint32_t julianDayNumber, uint32_t *year, uint32_t *month, uint32_t *day);

// The Julian day and its fraction of a time, set in it, as the almanac takes them
void compute_julian_date(timepoint_t *timepoint);

// The UTC time of a Julian date, to the nearest second, its Julian date set as compute_julian_date sets it
timepoint_t time_at(double julianDate);

/*
 * The time of day given for a time after last: on last's date, or on the next date where it is more than twelve hours
 * before last's time of day, as when sights go on past midnight UTC. nextDay says which
 */
timepoint_t time_of_day_after(const timepoint_t &last, uint32_t hour, uint32_t minute, uint32_t second, bool *nextDay);


/*
 * Holds the Earth's precession and nutation of an instant for every almanac until released; only the Earth's rotation
 * is computed for each. For many almanacs within a day, where they move by less than 0.2": precession some 0.14" a
 * day, and nutation's fastest terms about 0.1". The day's almanac holds them; a sight reduction never does
 */
void hold_earth_orientation(timepoint_t timepoint);
void release_earth_orientation();

void step0_set_time_body(almanac_t *almanac, timepoint_t timepoint, uint8_t body, Vector3D observerPosition);
void step0_iterate_position(almanac_t *observation, Vector3D observerPosition);
void step1_compute_earth(almanac_t *almanac);
void step2_compute_solar(almanac_t *almanac);
void step3_compute_ls_travel_time(almanac_t *almanac);
void step4_get_ls_chebyshev(almanac_t *almanac);
void step5_compute_ls_corrected_position(almanac_t *almanac);
void step6_compute_star_direction(almanac_t *almanac);
// Steps 1-6 are independent of the observer's position, steps 7-11 depend on it
void step7_add_observer_position(almanac_t *almanac);
void step8_compute_observed_direction(almanac_t *almanac);
void step9_apply_aberration(almanac_t *almanac);
void step10_apply_precession_nutation(almanac_t *almanac);
void step11_apply_earth_rotation(almanac_t *almanac);


void compute_ls_position(almanac_t *observation);
void compute_earth_attitude(timepoint_t timepoint, Vector3D attitude);
RecordState load_solar_system_coefficients(uint8_t body, timepoint_t timepoint, coefficient_set_t *coefficients);
void evaluate_chebyshev(double normalised_time, const float *coefficients, double *position, double *speed);
void get_solar_location_and_speed(uint8_t body, uint32_t julianDay, double julianTime, Vector3D *position, Vector3D *speed);
RecordState get_star_vector(uint8_t star, timepoint_t timepoint, Vector3D *direction, double *distance);


// The dip of the sea horizon below the astronomical horizon, radians, for a height of eye in meters
double horizon_dip(double heightOfEye, double terrestrialRefractionCoefficient);

// The refraction of a body seen at an apparent altitude, radians, by Bennett at the default pressure and temperature.
// Good down to about a degree below the horizon; it breaks down at 4.4 degrees below
double refraction_at_apparent_altitude(double apparentAltitude);

void step0_set_measurements(
    observation_t *observation,
    uint8_t body, timepoint_t timepoint, double sight, limb_t limb,
    double index_compensation, double height_of_eye);
void step1_compute_almanac(observation_t *observation);
void step2_correct_instrument_error(observation_t *observation);
void step3_convert_to_astronomical_horizon(observation_t *observation);
void step4_compensate_refraction(observation_t *observation);
void step5_apply_limb(observation_t *observation);
void step6_convert_to_geocentric_altitude(observation_t *observation);
void step7_compute_zenith_angle(observation_t *observation);
void step8_advance_to_fix(observation_t *observation);

// How a pair of observations fared in compute_intercepts, and the values the checks were made on
typedef struct pair_check_t {
    enum : uint8_t { ACCEPTED, NOT_COMPLETE, TOO_CLOSE, BARELY_CROSSING, CROSSING_BADLY } outcome = ACCEPTED;
    double separationAngle = 0;     // Radians, between the two bodies
    double zSquared = 0;            // How far the circles cross; at most zero if they do not cross at all
    double azimuthDifference = 0;   // Radians, at the intercept; only computed if the circles cross well
} pair_check_t;

bool compute_intercepts(
    const observation_t *leftBody,
    const observation_t *rightBody,
    Vector3D *intercept,
    Vector3D *inverseIntercept,
    pair_check_t *check,
    bool handed = false);

bool compute_left_intercept(const observation_t *leftBody, const observation_t *rightBody, Vector3D *intercept);

bool compute_observer_position(almanac_t *almanac, const Vector3D &observerLocation);
bool reduce_at_location(observation_t *observation, const Vector3D &observerLocation);
bool reduce_for_fix(observation_t *observation, const Vector3D &fixLocation);


constexpr almanac_magazine_t calculate_sky_position = {
    .length = 11,
    .bullets = {
        step1_compute_earth,
        step2_compute_solar,
        step3_compute_ls_travel_time,
        step4_get_ls_chebyshev,
        step5_compute_ls_corrected_position,
        step6_compute_star_direction,
        step7_add_observer_position,
        step8_compute_observed_direction,
        step9_apply_aberration,
        step10_apply_precession_nutation,
        step11_apply_earth_rotation
    }
};

constexpr almanac_magazine_t calculate_star_position = {
    .length = 7,
    .bullets = {
        step1_compute_earth,
        step6_compute_star_direction,
        step7_add_observer_position,
        step8_compute_observed_direction,
        step9_apply_aberration,
        step10_apply_precession_nutation,
        step11_apply_earth_rotation
    }
};

constexpr almanac_magazine_t calculate_solar_position = {
    .length = 10,
    .bullets = {
        step1_compute_earth,
        step2_compute_solar,
        step3_compute_ls_travel_time,
        step4_get_ls_chebyshev,
        step5_compute_ls_corrected_position,
        step7_add_observer_position,
        step8_compute_observed_direction,
        step9_apply_aberration,
        step10_apply_precession_nutation,
        step11_apply_earth_rotation
    }
};

// Rerun after setting step0.observerPosition and rewinding the state to BODY_LOCATED; works for stars and solar bodies
constexpr almanac_magazine_t iterate_sky_position = {
    .length = 5,
    .bullets = {
        step7_add_observer_position,
        step8_compute_observed_direction,
        step9_apply_aberration,
        step10_apply_precession_nutation,
        step11_apply_earth_rotation
    }
};

constexpr observation_magazine_t reduce_sight = {
    .length = 8,
    .bullets = {
        step1_compute_almanac,
        step2_correct_instrument_error,
        step3_convert_to_astronomical_horizon,
        step4_compensate_refraction,
        step5_apply_limb,
        step6_convert_to_geocentric_altitude,
        step7_compute_zenith_angle,
        step8_advance_to_fix
    }
};

#endif //NAVIPUTER_STARS_CALC_H
