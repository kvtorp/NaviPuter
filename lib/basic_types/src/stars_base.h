//
// Created by kvtor on 01/11/2026.
//

#ifndef NAVIPUTER_STARS_BASE_H
#define NAVIPUTER_STARS_BASE_H
#include <basic_types.h>
#include <vector.h>

constexpr uint8_t STAR_BIT = 128;
constexpr uint8_t STAR_INVALID = 255;
constexpr uint8_t SOLAR_INVALID = 255;

constexpr uint8_t SOLAR(const uint8_t n) { return ((n) < 8 ? (n) : SOLAR_INVALID ); }
constexpr uint8_t STAR(const uint8_t n) { return ((n) < STAR_BIT - 1 ? (n) + STAR_BIT : STAR_INVALID); }


constexpr uint8_t SOLAR_SUN = SOLAR(0);
constexpr uint8_t SOLAR_VENUS = SOLAR(1);
constexpr uint8_t SOLAR_BEAM = SOLAR(2);
constexpr uint8_t SOLAR_EARTH = SOLAR(3);
constexpr uint8_t SOLAR_MOON = SOLAR(4);
constexpr uint8_t SOLAR_MARS = SOLAR(5);
constexpr uint8_t SOLAR_JUPITER = SOLAR(6);
constexpr uint8_t SOLAR_SATURN = SOLAR(7);

constexpr bool IS_STAR(const uint8_t id) { return id >= STAR_BIT && id < STAR_INVALID; }
constexpr bool IS_SOLAR(const uint8_t id) { return id <= SOLAR_SATURN; }
constexpr bool NEEDS_BEAM(const uint8_t id) { return id == SOLAR_MOON || id == SOLAR_EARTH; }
constexpr uint8_t STAR_INDEX(const uint8_t id) { return IS_STAR(id) ? id - STAR_BIT : STAR_INVALID; }
constexpr uint8_t SOLAR_INDEX(const uint8_t id) { return IS_SOLAR(id) ? id : SOLAR_INVALID; }

static constexpr uint32_t J2000 = 2451545; // Julian days until 2000-01-01 12:00:00 UTC
constexpr double LIGHTSPEED = 299792.458; // km/s
constexpr int CHEBYSHEV_DEGREE = 7; // Remember that a degree-N polynomial needs N+1 coefficients

constexpr double TIME_TT_UTC_DIFFERENCE_JD = 69.184 / 86400.0;


typedef struct coefficient_set_t {
    float xCoefficients[CHEBYSHEV_DEGREE + 1] = {};
    float yCoefficients[CHEBYSHEV_DEGREE + 1] = {};
    float zCoefficients[CHEBYSHEV_DEGREE + 1] = {};
} coefficient_set_t;


typedef struct observation_t {
    enum { NEW, TIME_BODY_SET, BODY_IS_SOLAR, TRIAL_DISTANCE_KNOWN, LIGHT_TIME_ESTIMATED, LIGHT_TIME_COEFFICIENTS_LOADED, BODY_IS_STAR, GEOCENTRIC_DIRECTION_KNOWN, COMPLETE, ERROR } state = NEW;
    enum { NONE, BAD_BODY, FILE_ERROR  } reason = NONE;
    struct {
        uint8_t body = 255;
        timepoint_t timepoint;
    } step0;
    struct {
        coefficient_set_t beam = {};
        coefficient_set_t earth = {};
        Vector3D earthPosition = { 0, 0, 0};
        Vector3D earthVelocity = { 0, 0, 0};
    } step1;
    struct {
        coefficient_set_t body = {};
        Vector3D preLightPosition = { 0, 0, 0};
        double distance = 0;
    } step2;
    struct {
        timepoint_t timepoint;
    } step3;
    struct {
        coefficient_set_t beam = {};
        coefficient_set_t body = {};
    } step4;
    struct {
        Vector3D position = { 0, 0, 0};
        Vector3D direction = { 0, 0, 0};
        double distance = 0;
    } step5;
    struct {
        Vector3D direction = { 0, 0, 0};
    } step6;
} observation_t;

typedef void (*edge_function)(observation_t *o);

typedef struct {
    const int length;
    const edge_function bullets[10];
} magazine_t;

typedef struct coefficient_result {
    coefficient_set_t coefficients = {};
    RecordState state = RecordState::Empty;
} coefficient_result;

typedef struct position_result {
    Vector3D direction = {};
    double distance = 0;
    RecordState state = RecordState::Empty;
} vector_result;


#endif //NAVIPUTER_STARS_BASE_H
