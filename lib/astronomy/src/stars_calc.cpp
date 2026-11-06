//
// Created by kvtor on 01/11/2026.
//

#include <vector.h>
#include "stars_base.h"
#include "stars_persistence.h"
#include "stars_calc.h"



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
    Serial.println("LC00");
    coefficient_result result = {};

    Serial.println("LC01");
    solarSystemEphemeris.getCoefficients(body, timepoint, &result);

    Serial.println("LC02");
    *coefficients = result.coefficients;

    Serial.println("LC03");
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


void step0_set_time_body(observation_t *observation, const timepoint_t timepoint, const uint8_t body) {
    if (observation->state != observation_t::NEW) {
        return;
    }

    observation->state = observation_t::ERROR;

    if (!IS_SOLAR(body) && !IS_STAR(body)) {
        Serial.println("Neither planet nor star");
        observation->step0.body = SOLAR_INVALID;
        observation->reason = observation_t::BAD_BODY;
        return;
    }

    observation->step0.body = body;

    observation->step0.timepoint = timepoint;

    compute_julian_date(&observation->step0.timepoint);

    observation->step0.timepoint.chebyshevTime = 2 * observation->step0.timepoint.julianDateFraction - 1;

    observation->state = observation->TIME_BODY_SET;
}

void step1_compute_earth(observation_t *observation) {
    Serial.println("CE00");

    if (observation->state != observation->TIME_BODY_SET) {
    Serial.println("CE01");
        return;
    }

    Serial.println("CE02");
    observation->state = observation->ERROR;

    Serial.println("CE03");
    solarSystemEphemeris.begin();

    Serial.println("CE04");
    const bool beam_coefficients_loaded = load_solar_system_coefficients(
        SOLAR_BEAM,
        observation->step0.timepoint,
        &observation->step1.beam);

    Serial.println("CE05");

    if (!beam_coefficients_loaded) {
    Serial.println("CE06");
        observation->reason = observation->FILE_ERROR;
        Serial.println("No coefficients for BEAM");
        return;
    }

    Serial.println("CE07");
    const bool earth_coefficients_loaded = load_solar_system_coefficients(
        SOLAR_EARTH,
        observation->step0.timepoint,
        &observation->step1.earth);

    Serial.println("CE08");
    if (!earth_coefficients_loaded) {
    Serial.println("CE09");
        observation->reason = observation->FILE_ERROR;
        Serial.println("No coefficients for earth");
        return;
    }
    Serial.println("CE10");

    solarSystemEphemeris.end();

    Serial.println("CE11");

    Vector3D A = {.x = 0, .y = 0, .z = 0};
    Vector3D B = {.x = 0, .y = 0, .z = 0};
    Vector3D V1 = {.x = 0, .y = 0, .z = 0};
    Vector3D V2 = {.x = 0, .y = 0, .z = 0};

    Serial.println("CE12");
    get_solar_vectors(
        observation->step0.timepoint.chebyshevTime,
        observation->step1.beam,
        &A, &V1);
    Serial.println("CE13");
    get_solar_vectors(
        observation->step0.timepoint.chebyshevTime,
        observation->step1.earth,
        &B, &V2);

    Serial.println("CE14");
    observation->step1.earthPosition = A + B;
    Serial.println("CE15");
    observation->step1.earthVelocity = V1 + V2;

    Serial.println("CE16");

    observation->state =
            IS_STAR(observation->step0.body) ? observation_t::BODY_IS_STAR : observation_t::BODY_IS_SOLAR;
    Serial.println("CE17");

}

void step2_compute_solar(observation_t *observation) {
    if (observation->state != observation->BODY_IS_SOLAR) {
        return;
    }

    observation->state = observation->ERROR;

    Vector3D A = {.x = 0, .y = 0, .z = 0};
    Vector3D B = {.x = 0, .y = 0, .z = 0};
    Vector3D Vdummy = {.x = 0, .y = 0, .z = 0};

    const bool body_coefficients_loaded = load_solar_system_coefficients(
        observation->step0.body,
        observation->step0.timepoint,
        &observation->step2.body);

    if (!body_coefficients_loaded) {
        observation->reason = observation->FILE_ERROR;
        Serial.println("No coefficients for body");
        return;
    }

    if (NEEDS_BEAM(observation->step0.body)) {
        get_solar_vectors(
            observation->step0.timepoint.chebyshevTime,
            observation->step1.beam,
            &A, &Vdummy);
    } else {
        A = {.x = 0, .y = 0, .z = 0};
    }

    get_solar_vectors(
        observation->step0.timepoint.chebyshevTime,
        observation->step2.body,
        &B, &Vdummy);

    observation->step2.preLightPosition = A + B;

    observation->step2.distance = norm(observation->step1.earthPosition - (A + B));

    observation->state = observation->TRIAL_DISTANCE_KNOWN;
}

void step3_compute_ls_travel_time(observation_t *observation) {
    if (observation->state != observation->TRIAL_DISTANCE_KNOWN) {
        return;
    }

    observation->state = observation->ERROR;

    constexpr double LIGHTSPEED_DAY = LIGHTSPEED * 24 * 60 * 60; // km/day
    const double fractional_day = observation->step2.distance / LIGHTSPEED_DAY;

    observation->step3.timepoint = observation->step0.timepoint;
    observation->step3.timepoint.year = 0;
    observation->step3.timepoint.month = 0;
    observation->step3.timepoint.day = 0;
    observation->step3.timepoint.hour = 0;
    observation->step3.timepoint.minute = 0;
    observation->step3.timepoint.second = 0;

    observation->step3.timepoint.julianDateFraction -= fractional_day;

    if (observation->step3.timepoint.julianDateFraction < 0) {
        observation->step3.timepoint.julianDateFraction += 1;
        observation->step3.timepoint.julianDay -= 1;
    }

    observation->step3.timepoint.julianDate =
            double(observation->step3.timepoint.julianDay) +
            observation->step3.timepoint.julianDateFraction;

    observation->step3.timepoint.chebyshevTime = 2 * observation->step3.timepoint.julianDateFraction - 1;

    observation->state = observation->LIGHT_TIME_ESTIMATED;
}

void step4_get_ls_chebyshev(observation_t *observation) {
    if (observation->state != observation->LIGHT_TIME_ESTIMATED) {
        return;
    }

    observation->state = observation->ERROR;
    bool beam_coefficients_loaded = false;

    if (NEEDS_BEAM(observation->step0.body)) {
        beam_coefficients_loaded = load_solar_system_coefficients(
            SOLAR_BEAM,
            observation->step3.timepoint,
            &observation->step4.beam);
    } else {
        observation->step4.beam = coefficient_set_t{};
        beam_coefficients_loaded = true;
    }

    if (!beam_coefficients_loaded) {
        observation->reason = observation->FILE_ERROR;
        Serial.println("No coefficients for BEAM 2");
        return;
    }

    const bool body_coefficients_loaded = load_solar_system_coefficients(
        observation->step0.body,
        observation->step3.timepoint,
        &observation->step4.body);

    if (!body_coefficients_loaded) {
        observation->reason = observation->FILE_ERROR;
        Serial.println("No coefficients for body");
        return;
    }

    observation->state = observation->LIGHT_TIME_COEFFICIENTS_LOADED;
}

void step5_compute_ls_corrected_position(observation_t *observation) {
    if (observation->state != observation->LIGHT_TIME_COEFFICIENTS_LOADED) {
        return;
    }

    observation->state = observation->ERROR;

    Vector3D A = {.x = 0, .y = 0, .z = 0};
    Vector3D B = {.x = 0, .y = 0, .z = 0};
    Vector3D V = {.x = 0, .y = 0, .z = 0};

    get_solar_vectors(
        observation->step3.timepoint.chebyshevTime,
        observation->step4.beam,
        &A, &V);
    get_solar_vectors(
        observation->step3.timepoint.chebyshevTime,
        observation->step4.body,
        &B, &V);

    observation->step5.position = A + B;
    observation->step5.distance = norm(observation->step5.position - observation->step1.earthPosition);
    observation->step5.direction = unit(observation->step5.position - observation->step1.earthPosition);

    observation->state = observation->GEOCENTRIC_DIRECTION_KNOWN;
}

void step6_compute_star_direction(observation_t *observation) {
    if (observation->state != observation->BODY_IS_STAR) {
        return;
    }

    observation->state = observation->ERROR;

    const bool star_loaded = get_star_vector(
        observation->step0.body,
        observation->step0.timepoint,
        &observation->step5.direction, &observation->step5.distance);

    if (!star_loaded) {
        observation->reason = observation->FILE_ERROR;
        Serial.println("No direcction for star");
        return;
    }

    observation->state = observation->GEOCENTRIC_DIRECTION_KNOWN;
}

void step7_apply_aberration(observation_t *observation) {
    if (observation->state != observation->GEOCENTRIC_DIRECTION_KNOWN) {
        return;
    }

    const Vector3D correction = observation->step1.earthVelocity / LIGHTSPEED;

    observation->step6.direction = unit(observation->step5.direction + correction);

    observation->state = observation->COMPLETE;
}

