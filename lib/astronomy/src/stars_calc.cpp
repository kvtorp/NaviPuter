//
// Created by kvtor on 01/11/2026.
//

#include <vector.h>
#include "stars_base.h"
#include "stars_persistence.h"



static timepoint_t now;

void set_now(timepoint_t n) {
    now = n;
}

timepoint_t get_now() {
    return now;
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


bool load_solar_system_coefficients(uint8_t body, uint32_t julian_day, coefficient_set_t *coefficients) {
    int planets = open(ASTRO_SOLAR_SYSTEM_EPHEMERIS, O_RDONLY);

    if (!planets) {
        Serial.println("No planet positions");
        return false;
    }

    PlanetsHeader header = PlanetsHeader(planets);
    PlanetsRecord record = PlanetsRecord(planets, header);

    header.read();

    if (header.getState() != RecordState::Synced) {
        close(planets);
        Serial.println("Planets positions header could not be read");
        return false;
    }

    if (header.getFileType() != 1) {
        close(planets);
        Serial.println("Planet positions file is not a planet positions file");
        return false;
    }

    uint32_t startDay = header.getJulianStart();
    uint16_t numberOfDays = header.getNumDays();

    if (julian_day < startDay || julian_day > startDay + numberOfDays - 1) {
        close(planets);
        return false;
    }

    record.readRecord(body, julian_day - startDay);

    if (record.getState() != RecordState::Synced) {
        close(planets);
        return false;
    }

    close(planets);

    for (int i = 0; i <= CHEBYSHEV_DEGREE; i++) {
        coefficients->xCoefficients[i] = record.getXCoefficient(i);
        coefficients->yCoefficients[i] = record.getYCoefficient(i);
        coefficients->zCoefficients[i] = record.getZCoefficient(i);
    }

    return true;
}


bool get_star_vector(uint8_t star, uint32_t year, uint32_t month, Vector3D *direction, double *distance) {
    if (!IS_STAR(star)) {
        Serial.println("Body is not a star");
        return false;
    }

    int stars = open(ASTRO_STAR_EPHEMERIS, O_RDONLY);

    if (!stars) {
        Serial.println("No star positions");
        return false;
    }

    StarPositionsHeader header = StarPositionsHeader(stars);
    StarPositionsRecord record = StarPositionsRecord(stars, header);

    header.read();

    if (header.getState() != RecordState::Synced) {
        close(stars);
        return false;
    }

    if (header.getFileType() != 3) {
        close(stars);
        Serial.println("Star positions file is not a star positions file");
        return false;
    }

    const uint8_t numberOfStars = header.getNumStars();
    const uint32_t startYear = header.getStartYear();
    const uint8_t numberOfYears = header.getNumYears();

    if (STAR_INDEX(star) >= numberOfStars) {
        close(stars);
        Serial.println("Star not in position file");
        return false;
    }

    if (startYear > year) {
        close(stars);
        Serial.println("Year before start of position file");
        return false;
    }

    if (year > startYear + numberOfYears - 2) {
        close(stars);
        Serial.println("Year after end of position file");
        return false;
    }

    record.readRecord(star, year - startYear);

    if (record.getState() != RecordState::Synced) {
        close(stars);
        Serial.println(star);
        Serial.println(year);
        return false;
    }

    Vector3D startDirection = {.x = record.getX(), .y = record.getY(), .z = record.getZ()};
    *distance = record.getDistance();

    record.reset();
    record.readRecord(star, year - startYear + 1);

    if (record.getState() != RecordState::Synced) {
        close(stars);
        Serial.println(star);
        Serial.println(int(year + 1));
        return false;
    }

    Vector3D endDirection = {.x = record.getX(), .y = record.getY(), .z = record.getZ()};

    close(stars);

    *direction = unit((13 - month) * startDirection + (month - 1) * endDirection);

    return true;
}


void step0_set_time_body(observation_t *observation, const timepoint_t timepoint, const uint8_t body) {
    if (observation->state != observation->NEW) {
        return;
    }

    observation->state = observation->ERROR;

    if (!IS_SOLAR(body) && !IS_STAR(body)) {
        Serial.println("Neither planet nor star");
        observation->step0.body = SOLAR_INVALID;
        observation->reason = observation->BAD_BODY;
        return;
    }

    observation->step0.body = body;

    observation->step0.timepoint = timepoint;

    compute_julian_date(&observation->step0.timepoint);

    observation->step0.timepoint.chebyshevTime = 2 * observation->step0.timepoint.julianDateFraction - 1;

    observation->state = observation->TIME_BODY_SET;
}

void step1_compute_earth(observation_t *observation) {
    if (observation->state != observation->TIME_BODY_SET) {
        return;
    }

    observation->state = observation->ERROR;

    const bool beam_coefficients_loaded = load_solar_system_coefficients(
        SOLAR_BEAM,
        observation->step0.timepoint.julianDay,
        &observation->step1.beam);

    if (!beam_coefficients_loaded) {
        observation->reason = observation->FILE_ERROR;
        Serial.println("No coefficients for BEAM");
        return;
    }

    const bool earth_coefficients_loaded = load_solar_system_coefficients(
        SOLAR_EARTH,
        observation->step0.timepoint.julianDay,
        &observation->step1.earth);

    if (!earth_coefficients_loaded) {
        observation->reason = observation->FILE_ERROR;
        Serial.println("No coefficients for earth");
        return;
    }

    Vector3D A = {.x = 0, .y = 0, .z = 0};
    Vector3D B = {.x = 0, .y = 0, .z = 0};
    Vector3D V1 = {.x = 0, .y = 0, .z = 0};
    Vector3D V2 = {.x = 0, .y = 0, .z = 0};

    get_solar_vectors(
        observation->step0.timepoint.chebyshevTime,
        observation->step1.beam,
        &A, &V1);
    get_solar_vectors(
        observation->step0.timepoint.chebyshevTime,
        observation->step1.earth,
        &B, &V2);

    observation->step1.earthPosition = A + B;
    observation->step1.earthVelocity = V1 + V2;


    observation->state =
            IS_STAR(observation->step0.body) ? observation->BODY_IS_STAR : observation->BODY_IS_SOLAR;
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
        observation->step0.timepoint.julianDay,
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
            observation->step3.timepoint.julianDay,
            &observation->step4.beam);
    } else {
        observation->step4.beam = {0, 0, 0, 0, 0, 0, 0, 0};
        beam_coefficients_loaded = true;
    }

    if (!beam_coefficients_loaded) {
        observation->reason = observation->FILE_ERROR;
        Serial.println("No coefficients for BEAM");
        return;
    }

    const bool body_coefficients_loaded = load_solar_system_coefficients(
        observation->step0.body,
        observation->step3.timepoint.julianDay,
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
        observation->step0.timepoint.year, observation->step0.timepoint.month,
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

