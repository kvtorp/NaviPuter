#include "astro_logging.h"
#include <Arduino.h>
#include <logging.h>
#include <angles.h>
#include <vector.h>


static void dump_vector(const char *label, const Vector3D &v) {
    log_text("%s ( %.6f, %.6f, %.6f )\n", label, v.x, v.y, v.z);
}

// A direction as right ascension and declination
static void dump_direction(const char *label, const Vector3D &direction) {
    double hours = 0;
    double degrees = 0;
    right_ascension_declination(direction, &hours, &degrees);

    char rightAscension[24];
    char declination[24];
    format_hms(rightAscension, sizeof(rightAscension), hours);
    format_dms(declination, sizeof(declination), degrees);

    dump_vector(label, direction);
    log_text("  RA %s  Dec %s\n", rightAscension, declination);
}

// An angle in radians, as degrees and minutes of arc
static void dump_angle(const char *label, const double radians) {
    char text[24];
    format_dms(text, sizeof(text), rad2deg(radians));

    log_text("%s %s\n", label, text);
}

// A location as geocentric latitude and east longitude
static void dump_location(const char *label, const Vector3D &location) {
    // The zero location: the earth's centre, where a sight starts before it is reduced at a location
    if (norm(location) == 0) {
        log_text("%s: none, the earth's centre\n", label);
        return;
    }

    log_text("%s %.6f %.6f\n", label, rad2deg(asin(location.z / norm(location))),
             rad2deg(atan2(location.y, location.x)));
}


void serial_dump_almanac(const almanac_t &almanac) {
    const timepoint_t &time = almanac.step0.timepoint;

    log_text("Almanac, step 0\n");
    log_text("JD %.6f, day %lu, fraction %.8f\n", time.julianDate, (unsigned long) time.julianDay,
             time.julianDateFraction);
    log_text("Earth attitude\n");
    dump_vector("x", almanac.step0.equinoxXAxis);
    dump_vector("y", almanac.step0.equatorYAxis);
    dump_vector("z", almanac.step0.celestialPoleZAxis);
    log_text("|x| = %.8f  |y| = %.8f  |z| = %.8f\n", norm(almanac.step0.equinoxXAxis),
             norm(almanac.step0.equatorYAxis), norm(almanac.step0.celestialPoleZAxis));

    const Vector3D xCrossY = cross(almanac.step0.equinoxXAxis, almanac.step0.equatorYAxis);
    dump_vector("x cross y", xCrossY);
    log_text("|x cross y| = %.8f  |x cross y - z| = %.8f\n", norm(xCrossY),
             norm(xCrossY - almanac.step0.celestialPoleZAxis));

    log_text("Step 1\n");
    dump_vector("Earth position, km", almanac.step1.earthPosition);
    log_text("Step 2\n");
    dump_vector("Position at observation, km", almanac.step2.preLightPosition);
    log_text("Naive distance %.3f km\n", almanac.step2.distance);
    log_text("Step 3\n");
    log_text("Light time %.2f min\n", (time.julianDate - almanac.step3.timepoint.julianDate) * 24 * 60);
    log_text("Step 5\n");
    dump_vector("Light time corrected position, km", almanac.step5.position);
    log_text("Step 8\n");
    dump_vector("Direction from observer", almanac.step8.direction);
    log_text("Distance %.6f km\n", almanac.step8.distance);
    log_text("Step 9\n");
    dump_direction("Aberrated direction, ICRS", almanac.step9.directionIcrs);
    log_text("Step 10\n");
    dump_direction("Precessed and nutated direction", almanac.step10.directionOfDate);
    log_text("Step 11\n");
    dump_location("Ground position, geocentric latitude and east longitude", almanac.step11.groundLocation);
}


void serial_dump_observation(const observation_t &observation) {
    const timepoint_t &time = observation.step0.timepoint;

    log_text("Observation, step 0: as entered\n");
    log_text("Body %u, state %d\n", (unsigned) observation.step0.body, (int) observation.state);
    log_text("%04lu-%02lu-%02lu %02lu:%02lu:%02lu UTC\n", (unsigned long) time.year, (unsigned long) time.month,
             (unsigned long) time.day, (unsigned long) time.hour, (unsigned long) time.minute,
             (unsigned long) time.second);
    dump_angle("Sextant altitude", observation.step0.rawSight);
    log_text("Limb %d, height of eye %.2f m\n", (int) observation.step0.limb, observation.step0.heightOfEye);
    dump_angle("Index compensation", observation.step0.indexCompensation);
    dump_location("Observer, geocentric latitude and east longitude", observation.step0.observerLocation);

    log_text("Step 1: almanac\n");
    dump_location("Ground position, geocentric latitude and east longitude",
                  observation.step1.almanac.step11.groundLocation);
    dump_angle("True azimuth", observation.step1.almanac.step0.trueAzimuth);
    log_text("Step 2\n");
    dump_angle("Instrument error corrected", observation.step2.instrumentErrorCorrectedSight);
    log_text("Step 3\n");
    dump_angle("Dip", observation.step3.dip);
    dump_angle("Astronomical horizon altitude", observation.step3.astronomicalHorizonAltitude);
    log_text("Step 4\n");
    dump_angle("Refraction", observation.step4.refraction);
    dump_angle("Unrefracted altitude", observation.step4.unrefractedAltitude);
    log_text("Step 5\n");
    dump_angle("Body centre altitude", observation.step5.bodyCenterAltitude);
    log_text("Step 6\n");
    dump_angle("Geocentric altitude", observation.step6.geocentricAltitude);
    log_text("Step 7\n");
    dump_angle("Zenith angle", observation.step7.zenithAngle);
    log_text("Step 8\n");
    log_text("Run to the fix %.3f nm, course %.1f\n", observation.step0.runDistance,
             rad2deg(observation.step0.runCourse));
    dump_location("Ground position moved on to the fix", observation.step8.groundLocation);
}


void serial_dump_horizon(const horizon_position_t &position) {
    log_text("Horizon position, of the centre\n");
    dump_angle("True azimuth", position.azimuth);
    dump_angle("Geometric altitude", position.geometricAltitude);

    if (!position.observable) {
        log_text("Not observable, more than a degree below the horizon\n");
        return;
    }

    dump_angle("Refraction", position.refraction);
    dump_angle("Apparent altitude", position.apparentAltitude);
    dump_angle("Dip", position.dip);
    dump_angle("Sextant altitude", position.sextantAltitude);
}
