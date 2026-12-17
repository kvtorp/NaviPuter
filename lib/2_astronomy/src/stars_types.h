#ifndef NAVIPUTER_STARS_TYPES_H
#define NAVIPUTER_STARS_TYPES_H
#include <Arduino.h>
#include <basic_types.h>
#include <file_formats_types.h>

// The definitions header of astronomy: constants, types and constexpr only, see info/layering.md

// The body numbers, SOLAR_SUN and the rest, are NaviFication's (decisions/bodies.toml), generated into
// file_formats_types.h with the count, which bodies the navigator can choose, and each one's centre
constexpr uint8_t STAR_BIT = FIRST_STAR;
constexpr uint8_t STAR_INVALID = NO_BODY;
constexpr uint8_t SOLAR_INVALID = NO_BODY;

constexpr uint8_t SOLAR(const uint8_t n) { return ((n) < SOLAR_BODY_COUNT ? (n) : SOLAR_INVALID ); }
constexpr uint8_t STAR(const uint8_t n) { return ((n) < STAR_BIT - 1 ? (n) + STAR_BIT : STAR_INVALID); }

constexpr bool IS_STAR(const uint8_t id) { return id >= STAR_BIT && id < STAR_INVALID; }
constexpr bool IS_SOLAR(const uint8_t id) { return id < SOLAR_BODY_COUNT; }

/*
 * The Earth and the Moon are in the ephemeris relative to their centre, the Earth-Moon barycentre, the others to the
 * solar system's barycentre (bodies.toml, center). The almanac reads the Earth's centre's series and adds it to the
 * Earth's, and to any body that shares that centre: so every centre must be the Earth's, itself on the barycentre
 */
constexpr uint8_t EARTH_CENTRE = solar_centre(SOLAR_EARTH);
constexpr bool NEEDS_CENTRE(const uint8_t id) { return solar_centre(id) != NO_BODY; }

constexpr bool centres_are_the_earths(const uint8_t from = 0) {
    return from >= SOLAR_BODY_COUNT ||
           ((solar_centre(from) == NO_BODY || solar_centre(from) == EARTH_CENTRE) && centres_are_the_earths(from + 1));
}

static_assert(EARTH_CENTRE != NO_BODY && solar_centre(EARTH_CENTRE) == NO_BODY && centres_are_the_earths(),
              "bodies.toml: the almanac adds one centre, the Earth's, itself on the solar system's barycentre");
constexpr uint8_t STAR_INDEX(const uint8_t id) { return IS_STAR(id) ? id - STAR_BIT : STAR_INVALID; }
constexpr uint8_t SOLAR_INDEX(const uint8_t id) { return IS_SOLAR(id) ? id : SOLAR_INVALID; }

static constexpr uint32_t J2000 = 2451545; // Julian days until 2000-01-01 12:00:00 UTC
constexpr double LIGHTSPEED = 299792.458; // km/s
// The degree of the ephemeris' Chebyshev series, from the coefficients per axis its file holds (NaviFication)
constexpr int CHEBYSHEV_DEGREE = SOLAR_EPHEMERIS_COEFFICIENTS - 1;
constexpr double EARTH_ROTATION_RATE = 7.292115146706979e-5; // rad/s, rate of the Earth Rotation Angle (IERS 2010)
constexpr double STANDARD_ATMOSPHERE_REFRACTION_COEFFICIENT = 0.17;

// Bennett's formula is in degrees: R = cot(h + 7.31 / (h + 4.4)) minutes of arc, h and the fraction in degrees. The
// fraction cannot be taken in radians by scaling these two alone, as it is not linear in h
constexpr double REFRACTION_BENNETT_NOMINATOR = 7.31; // Degrees squared
constexpr double REFRACTION_BENNETT_DENOMINATOR = 4.4; // Degrees
constexpr double REFRACTION_BENNETT_PRESSURE_REFERENCE = 101000; // Pascal
constexpr double REFRACTION_BENNETT_TEMPERATURE_REFERENCE = 283.15; // Kelvin
constexpr double REFRACTION_DEFAULT_PRESSURE = 101325; // Pascal
// Deliberately 24 C, a July night in the Mediterranean, not Bennett's 10 C: refraction some 5% below the Nautical
// Almanac's standard table, which is for 10 C and 1010 hPa
constexpr double REFRACTION_DEFAULT_TEMPERATURE = 297.15; // Kelvin


constexpr double SUN_RADIUS = 695700; // km
constexpr double MOON_RADIUS = 1737.4; // km


constexpr double TIME_TT_UTC_DIFFERENCE_JD = 69.184 / 86400.0;
constexpr double TIME_UT1_UTC_DIFFERENCE = 0;

constexpr double ARCSECONDS_TO_RADIANS = 4.84813681109536e-6;


typedef struct coefficient_set_t {
    float xCoefficients[CHEBYSHEV_DEGREE + 1] = {};
    float yCoefficients[CHEBYSHEV_DEGREE + 1] = {};
    float zCoefficients[CHEBYSHEV_DEGREE + 1] = {};
} coefficient_set_t;


typedef struct almanac_t {
    enum {
        NEW,
        TIME_BODY_SET,
        BODY_IS_SOLAR,
        TRIAL_DISTANCE_KNOWN,
        LIGHT_TIME_ESTIMATED,
        LIGHT_TIME_COEFFICIENTS_LOADED,
        BODY_IS_STAR,
        BODY_LOCATED, // Observer-independent work done; rewind here to iterate on a new observer position
        OBSERVER_POSITION_SET,
        OBSERVED_DIRECTION_KNOWN,
        ABERRATION_APPLIED,
        PRECESSION_NUTATION_APPLIED,
        COMPLETE, ERROR
    } state = NEW;
    // Why it went to ERROR: the date outside the span of every copy of the data, or no copy holding the record sound.
    // In the padding after the state, so the stored observations keep their layout
    enum Reason : uint8_t { NONE, BAD_BODY, OUT_OF_SPAN, DAMAGED } reason = NONE;
    struct {
        uint8_t body = SOLAR_INVALID;
        timepoint_t timepoint;

        // True-of-date axes in ICRS
        Vector3D equinoxXAxis = {};
        Vector3D equatorYAxis = {};
        Vector3D celestialPoleZAxis = {};
        double angleGAST = 0;
        Vector3D observerPosition = {}; // km, ICRS, relative to earth's center
        double trueAzimuth = 0; // Radians, clockwise from true north, measured around the geodetic location
        Vector3D geodeticLocation = {}; // Ellipsoid normal (local plumb vertical) at the observer, earth-fixed
        double verticalDeflection = 0; // Angle between geodetic and geocentric location, radians
    } step0;
    struct {
        coefficient_set_t beam = {};
        coefficient_set_t earth = {};
        Vector3D earthPosition = { 0, 0, 0}; // km, ICRS, barycentric position of earth's center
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
        Vector3D position = { 0, 0, 0}; // km, ICRS, barycentric, light-time corrected
        Vector3D velocity = { 0, 0, 0}; // km/s, ICRS, barycentric, at the same time
    } step5;
    struct {
        Vector3D direction = { 0, 0, 0};
        double distance = 0;
    } step6;
    struct {
        Vector3D observerPosition = { 0, 0, 0}; // km, ICRS, barycentric
        Vector3D observerVelocity = { 0, 0, 0}; // km/s, ICRS, barycentric: orbital plus diurnal
    } step7;
    struct {
        Vector3D direction = { 0, 0, 0}; // ICRS, from the observer
        double distance = 0;
        double angularRadius = 0; // radians
    } step8;
    struct {
        Vector3D directionIcrs = { 0, 0, 0};
    } step9;
    struct {
        Vector3D directionOfDate = { 0, 0, 0};
    } step10;
    struct {
        // The body's geographic position: earth-fixed geocentric location of the point that has the body in zenith
        Vector3D groundLocation = { 0, 0, 0};
    } step11;
} almanac_t;

// Where a body is seen from a place on earth, the sight reduction run in reverse: see stars_horizon.h. Of the centre
// of the body, radians. Of a body more than a degree below the horizon, only the azimuth and the geometric altitude
// are set: it cannot be seen, and its refraction is not known
typedef struct horizon_position_t {
    double azimuth = 0;             // Clockwise from true north, around the local plumb vertical; NAN at a pole
    double geometricAltitude = 0;   // Above the geodetic horizon, no refraction
    bool observable = false;        // No more than a degree below the horizon; the altitudes below are only set if so
    double refraction = 0;
    double apparentAltitude = 0;    // Above the astronomical horizon: where the eye sees it
    double dip = 0;                 // Of the sea horizon, for the height of eye
    double sextantAltitude = 0;     // Above the sea horizon: what a sextant without index error reads for the centre
} horizon_position_t;

typedef void (*almanac_edge)(almanac_t *o);

typedef enum : int8_t { LIMB_CENTER = 0, LIMB_LOWER = -1, LIMB_UPPER = 1 } limb_t;

typedef struct observation_t {
    enum {
        NEW,
        MEASUREMENTS_SET,
        ALMANAC_COMPUTED,
        INSTRUMENT_CORRECTION_APPLIED,
        ASTRONOMICAL_HORIZON_CONVERSION_APPLIED,
        REFRACTION_APPLIED,
        BODY_RADIUS_APPLIED,
        CONVERTED_TO_GEOCENTRIC,
        ZENITH_ANGLE_KNOWN,
        COMPLETE,
        ERROR,
        // Complete, but no inlier intercept was made from it: the sight is off, or the body misidentified.
        // Excluded from later calculations. Last, so stored states keep their values
        INACCURATE,
        // Complete, and in the pool, but in no intercept averaged into the fix: the sight is off by tens to hundreds
        // of nm. Still used, so that it shows in the spread of the fix. Last, so stored states keep their values
        SUSPECT,
        // Left out by the navigator. Kept for inspection, and out of every calculation until a reset reduces it
        // again. Last, so stored states keep their values
        EXCLUDED
    } state = NEW;

    // Why it went to ERROR, for the navigator to be told (reduction_failure_text). In the padding after the state, so
    // the stored observations keep their layout; read only right after a reduction, never from a stored one
    enum : uint8_t {
        NO_FAILURE,
        IMPLAUSIBLE_ENTRY,  // An entered value out of range
        NO_ALMANAC,         // The almanac could not be computed: step1.almanac.reason says why
        TOO_LOW,            // Less than a degree above the astronomical horizon, where refraction is not known
        RUN_REACHES_POLE    // The run between the sight and the fix reaches a pole
    } failure = NO_FAILURE;

    struct {
        timepoint_t timepoint;
        uint8_t body = SOLAR_INVALID;
        double rawSight = 0;
        limb_t limb = LIMB_CENTER;
        double indexCompensation = 0;
        double heightOfEye = 0;  // Meters
        Vector3D observerLocation = {};
        double terrestrialRefractionCoefficient = 0;
        // The run from the sight to the time of the fix, set by the fix calculation. Distance 0: stationary
        double runCourse = 0;   // Radians, true
        double runDistance = 0; // nm
    } step0;

    struct {
        almanac_t almanac;
    } step1;

    struct {
        double instrumentErrorCorrectedSight = 0;
    } step2;

    struct {
        double dip = 0;
        double astronomicalHorizonAltitude = 0;
    } step3;

    struct {
        double refraction = 0;
        double unrefractedAltitude = 0;
    } step4;

    struct {
        double bodyCenterAltitude = 0;
    } step5;

    struct {
        double geocentricAltitude = 0;
    } step6;

    struct {
        double zenithAngle = 0;
    } step7;

    struct {
        // The ground position moved on with the observer over the run, to the time of the fix: the centre of the
        // circle of position the fix uses. The ground position itself without a run
        Vector3D groundLocation = {};
    } step8;

} observation_t;

// The failure reasons sit in padding: the stored observations (memcpy'd whole) must keep their layout
static_assert(offsetof(almanac_t, step0) == 8, "almanac_t layout changed");
static_assert(offsetof(observation_t, step0) == 8, "observation_t layout changed");


typedef struct almanac_magazine_t {
    const int length;
    const almanac_edge bullets[12];
} almanac_magazine_t;

typedef struct coefficient_result {
    coefficient_set_t coefficients = {};
    RecordState state = RecordState::Empty;
} coefficient_result;

typedef struct position_result {
    Vector3D direction = {};
    double distance = 0;
    RecordState state = RecordState::Empty;
} position_result;

typedef void (*observation_edge)(observation_t *o);

typedef struct observation_magazine_t {
    const int length;
    const observation_edge bullets[10];
} observation_magazine_t;

// The outcome of a fix calculation, see calculate_fix in stars_fix.h. Here, so that the result log can store it
typedef struct fix_result_t {
    // RUN_TOO_LONG: the run from the earliest sight to the latest is beyond FIX_MAX_RUN, no fix is calculated
    enum { NO_FIX, CONVERGED, DIVERGED, RUN_TOO_LONG } outcome = NO_FIX;
    // Of a converged fix only. CONSISTENT and HEAVY_TAIL compare CEP75 / CEP50 with the shape ratio threshold.
    // MOON_OFF overrides them: the stars agree and the Moon alone does not, as with a wrong time or date
    enum { NOT_JUDGED, TOO_FEW_TO_JUDGE, CONSISTENT, HEAVY_TAIL, MOON_OFF } shape = NOT_JUDGED;
    bool legendary = false;         // Consistent, tight, and from enough sights: a job done thoroughly and well
    uint32_t sightCount = 0;        // Complete observations taken into the calculation
    uint32_t inaccurateCount = 0;   // Of those, the ones in no pool intercept, now marked INACCURATE
    uint32_t suspectCount = 0;      // Of those, the ones in no averaged intercept, now marked SUSPECT
    uint32_t usedCount = 0;         // Of those, the ones neither inaccurate nor suspect
    uint32_t interceptCount = 0;    // Intercepts of all accepted pairs, both of each pair
    uint32_t poolCount = 0;         // Intercepts within the coarse radius of the densest one, one of each pair
    uint32_t selectedCount = 0;     // Pool intercepts averaged into the final estimate
    uint32_t iterations = 0;
    // nm, nearest rank over all pool intercepts, from the final position. The scatter of the intercepts, not the
    // uncertainty of the position; never to be divided by the square root of the count, the intercepts are correlated
    double cep50 = 0;
    double cep75 = 0;
    double shapeRatio = 0;          // CEP75 / CEP50; 0 if CEP50 is 0
    double shapeRatioThreshold = 0; // The setting the shape was judged with
    position_coords position;       // Geodetic latitude and longitude, and the location; zero location without a fix
    bool logged = false;            // Written to the result log
    // Of MOON_OFF: nm, how far the Moon is off the fix of the stars, positive toward it; of several Moon sights that
    // agree their mean, of others the nearest. Not in the result log
    double moonOff = 0;
    // A running fix: the observer sailed a course at a speed while the sights were taken. Speed 0: a stationary fix.
    // The fix is for the time of the latest sight
    double runCourse = 0;           // Degrees, true
    double runSpeed = 0;            // Knots
    double runDistance = 0;         // nm, from the earliest sight to the latest
    timepoint_t fixTime;            // Of the latest sight; set with two sights or more
    // Why pairs gave no intercepts, for a NO_FIX to say: the bodies under 20 degrees apart, circles that only touch
    // (intercepts under 1000 nm apart), lines of position cutting under 20 degrees. Not in the result log
    uint32_t pairsTooClose = 0;
    uint32_t pairsTouching = 0;
    uint32_t pairsCuttingBadly = 0;
    // nm, how far the estimate moved in the last iteration and the one before: of a DIVERGED, the growth that stopped
    // it. Not in the result log
    double lastMovement = 0;
    double previousMovement = 0;
} fix_result_t;


// Where the position of an observation plan came from
typedef enum : uint8_t {
    PLAN_PLACE_NONE = 0,
    PLAN_PLACE_ORIGIN = 1,
    PLAN_PLACE_DESTINATION = 2,
    PLAN_PLACE_FIX = 3,
    PLAN_PLACE_WAYPOINT = 4
} plan_place_t;

// The date, time and position an observation plan is for: all three, or none, as the almanac needs all three
typedef struct plan_situation_t {
    bool known = false;
    timepoint_t time;               // UTC
    plan_place_t place = PLAN_PLACE_NONE;
    file_string placeName = {};     // The waypoint's name, or ORIGIN, DESTINATION, FIX
    position_coords position;
} plan_situation_t;

// A body of an observation plan: where it will be seen, if the plan has its situation
typedef struct planned_body_t {
    uint8_t body = SOLAR_INVALID;
    bool placed = false;            // The plan has its situation, and the body could be placed
    double altitude = 0;            // Radians: what the sextant reads, dip and refraction in; geometric below the horizon
    double azimuth = 0;             // Radians, true
} planned_body_t;




#endif //NAVIPUTER_STARS_TYPES_H
