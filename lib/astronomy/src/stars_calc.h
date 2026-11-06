//
// Created by kvtor on 01/11/2026.
//

#ifndef NAVIPUTER_STARS_CALC_H
#define NAVIPUTER_STARS_CALC_H

#include "stars_base.h"



void step0_set_time_body(observation_t *observation, timepoint_t timepoint, uint8_t body);
void step1_compute_earth(observation_t *observation);
void step2_compute_solar(observation_t *observation);
void step3_compute_ls_travel_time(observation_t *observation);
void step4_get_ls_chebyshev(observation_t *observation);
void step5_compute_ls_corrected_position(observation_t *observation);
void step6_compute_star_direction(observation_t *observation);
void step7_apply_aberration(observation_t *observation);

void compute_ls_position(observation_t *observation);
bool load_solar_system_coefficients(uint8_t body, timepoint_t *timepoint, coefficient_set_t *coefficients);
void evaluate_chebyshev(double normalised_time, const float *coefficients, double *position, double *speed);
void get_solar_location_and_speed(uint8_t body, uint32_t julianDay, double julianTime, Vector3D *position, Vector3D *speed);
bool get_star_vector(uint8_t star, timepoint_t timepoint, Vector3D *direction, double *distance);

void serial_dump_observation(const observation_t &observation);

void load_now();

void set_now(timepoint_t n);
timepoint_t get_now();

constexpr magazine_t calculate_sky_position = {
    .length = 7,
    .bullets = {
        step1_compute_earth,
        step2_compute_solar,
        step3_compute_ls_travel_time,
        step4_get_ls_chebyshev,
        step5_compute_ls_corrected_position,
        step6_compute_star_direction,
        step7_apply_aberration
    }
};

#endif //NAVIPUTER_STARS_CALC_H
