
#ifndef NAVIPUTER_STARS_H
#define NAVIPUTER_STARS_H
#include <screen.h>
#include "vector.h"
#include <basic_types.h>
#include <persistence.h>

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

constexpr double LIGHTSPEED = 299792.458;

typedef struct {
    float xCoefficients[CHEBYSHEV_DEGREE + 1];
    float yCoefficients[CHEBYSHEV_DEGREE + 1];
    float zCoefficients[CHEBYSHEV_DEGREE + 1];
} coefficient_set_t;

class StarCatalogueHeader : public FileRecord<4, 0> {
public:
    uint8_t getFileType() const {
        return getByte(0);
    }

    uint8_t getNumStars() const {
        return getByte(1);
    }
};

class StarCatalogueRecord : public FileRecord<19, StarCatalogueHeader::bufferLength> {
public:
    uint8_t getStarIndex() {
        return getByte(0);
    }

    const char *getStarName() {
        return (char *) (buffer + sizeof(uint8_t));
    }
};

class StarPositionsHeader : public FileRecord<9, 0> {
public:
    uint8_t getFileType() const {
        return getByte(0);
    }

    uint8_t getNumStars() const {
        return getByte(1);
    }

    uint32_t getStartYear() {
        return getInteger(2);
    }

    uint8_t getNumYears() const {
        return getByte(6);
    }
};

class StarPositionsRecord : public FileRecord<20, StarPositionsHeader::bufferLength> {
public:
    uint8_t getStarIndex() {
        return getByte(0);
    }

    uint8_t getYearIndex() {
        return getByte(1);
    }

    float getX() {
        return getFloat(2);
    }

    float getY() {
        return getFloat(6);
    }

    float getZ() {
        return getFloat(10);
    }

    float getDistance() {
        return getFloat(14);
    }
};


class PlanetsHeader : public FileRecord<9, 0> {
public:
    uint8_t getFileType() {
        return getByte(0);
    }

    uint32_t getJulianStart() {
        return getInteger(1);
    }

    uint16_t getNumDays() {
        return getShort(5);
    }
};


class PlanetsRecord : public FileRecord<101, PlanetsHeader::bufferLength> {
public:
    uint8_t getBodyIndex() {
        return getByte(0);
    }

    uint16_t getDayOffset() {
        return getShort(1);
    }

    float getXCoefficient(int order) {
        if (order < 0 || order > CHEBYSHEV_DEGREE) {
            return 0;
        }

        return getFloat(3 + order * sizeof(float));
    }

    float getYCoefficient(int order) {
        if (order < 0 || order > CHEBYSHEV_DEGREE) {
            return 0;
        }

        return getFloat(3 + (8 + order) * sizeof(float));
    }

    float getZCoefficient(int order) {
        if (order < 0 || order > CHEBYSHEV_DEGREE) {
            return 0;
        }

        return getFloat(3 + (16 + order) * sizeof(float));
    }
};

typedef struct {
    enum { NEW, TIME_BODY_SET, BODY_IS_SOLAR, TRIAL_DISTANCE_KNOWN, LIGHT_TIME_ESTIMATED, LIGHT_TIME_COEFFICIENTS_LOADED, BODY_IS_STAR, GEOCENTRIC_DIRECTION_KNOWN, COMPLETE, ERROR } state = NEW;
    enum { NONE, BAD_BODY, FILE_ERROR  } reason = NONE;
    struct {
        uint8_t body = 255;
        timepoint_t timepoint;
    } step0;
    struct {
        coefficient_set_t beam = {0, 0, 0, 0, 0, 0, 0, 0};
        coefficient_set_t earth = {0, 0, 0, 0, 0, 0, 0, 0};
        Vector3D earthPosition = { 0, 0, 0};
        Vector3D earthVelocity = { 0, 0, 0};
    } step1;
    struct {
        coefficient_set_t body = {0, 0, 0, 0, 0, 0, 0, 0};
        Vector3D preLightPosition = { 0, 0, 0};
        double distance = 0;
    } step2;
    struct {
        timepoint_t timepoint;
    } step3;
    struct {
        coefficient_set_t beam = {0, 0, 0, 0, 0, 0, 0, 0};
        coefficient_set_t body = {0, 0, 0, 0, 0, 0, 0, 0};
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


void step0_set_time_body(observation_t *observation, const timepoint_t timepoint, const uint8_t body);
void step1_compute_earth(observation_t *observation);

void step2_compute_solar(observation_t *observation);

void step3_compute_ls_travel_time(observation_t *observation);
void step4_get_ls_chebyshev(observation_t *observation);
void step5_compute_ls_corrected_position(observation_t *observation);
void step6_compute_star_direction(observation_t *observation);
void step7_apply_aberration(observation_t *observation);

void compute_ls_position(observation_t *observation);


bool load_solar_system_coefficients(uint8_t body, uint32_t julian_day, coefficient_set_t *coefficients);
void evaluate_chebyshev(double normalised_time, const float *coefficients, double *position, double *speed);

void get_solar_location_and_speed(uint8_t body, uint32_t julianDay, double julianTime, Vector3D *position, Vector3D *speed);
bool get_star_vector(uint8_t star, uint32_t year, uint32_t month, Vector3D *direction, double *distance);

void serial_dump_observation(const observation_t &observation);

void set_now(timepoint_t n);
timepoint_t get_now();

typedef void (*edge_function)(observation_t *o);

typedef struct {
    const int length;
    const edge_function bullets[10];
} magazine_t;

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


class AlmanacTest : public CalculationBase {
public:
    explicit  AlmanacTest() : CalculationBase("Test almanac") {}

    void display() override;

private:

    void compute_body(uint8_t body);
};


class AlmanacBase : public CalculationBase {
public:
    AlmanacBase(uint8_t b);

    void display() override;

protected:

    uint8_t body;
    void compute_body();

    static const char* getBodyname(uint8_t b);

};


class CheckStarFiles : public CalculationBase {
public:
    explicit CheckStarFiles()
        : CalculationBase("Check star files") {
    }

    void display() override;

};

#endif //NAVIPUTER_STARS_H
