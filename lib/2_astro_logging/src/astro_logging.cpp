#include "astro_logging.h"
#include <Arduino.h>
#include <angles.h>
#include <vector.h>


static void dump_vector(const char *label, const Vector3D &v) {
    Serial.printf("%s ( %.6f, %.6f, %.6f )\n", label, v.x, v.y, v.z);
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
    Serial.printf("  RA %s  Dec %s\n", rightAscension, declination);
}

// An angle in radians, as degrees and minutes of arc
static void dump_angle(const char *label, const double radians) {
    char text[24];
    format_dms(text, sizeof(text), rad2deg(radians));

    Serial.printf("%s %s\n", label, text);
}

// A location as geocentric latitude and east longitude
static void dump_location(const char *label, const Vector3D &location) {
    // The zero location: the earth's centre, where a sight starts before it is reduced at a location
    if (norm(location) == 0) {
        Serial.printf("%s: none, the earth's centre\n", label);
        return;
    }

    Serial.printf("%s %.6f %.6f\n", label, rad2deg(asin(location.z / norm(location))),
                  rad2deg(atan2(location.y, location.x)));
}


void serial_dump_almanac(const almanac_t &almanac) {
    const timepoint_t &time = almanac.step0.timepoint;

    Serial.println("Almanac, step 0");
    Serial.printf("JD %.6f, day %lu, fraction %.8f\n", time.julianDate, (unsigned long) time.julianDay,
                  time.julianDateFraction);
    Serial.println("Earth attitude");
    dump_vector("x", almanac.step0.equinoxXAxis);
    dump_vector("y", almanac.step0.equatorYAxis);
    dump_vector("z", almanac.step0.celestialPoleZAxis);
    Serial.printf("|x| = %.8f  |y| = %.8f  |z| = %.8f\n", norm(almanac.step0.equinoxXAxis),
                  norm(almanac.step0.equatorYAxis), norm(almanac.step0.celestialPoleZAxis));

    const Vector3D xCrossY = cross(almanac.step0.equinoxXAxis, almanac.step0.equatorYAxis);
    dump_vector("x cross y", xCrossY);
    Serial.printf("|x cross y| = %.8f  |x cross y - z| = %.8f\n", norm(xCrossY),
                  norm(xCrossY - almanac.step0.celestialPoleZAxis));

    Serial.println("Step 1");
    dump_vector("Earth position, km", almanac.step1.earthPosition);
    Serial.println("Step 2");
    dump_vector("Position at observation, km", almanac.step2.preLightPosition);
    Serial.printf("Naive distance %.3f km\n", almanac.step2.distance);
    Serial.println("Step 3");
    Serial.printf("Light time %.2f min\n", (time.julianDate - almanac.step3.timepoint.julianDate) * 24 * 60);
    Serial.println("Step 5");
    dump_vector("Light time corrected position, km", almanac.step5.position);
    Serial.println("Step 8");
    dump_vector("Direction from observer", almanac.step8.direction);
    Serial.printf("Distance %.6f km\n", almanac.step8.distance);
    Serial.println("Step 9");
    dump_direction("Aberrated direction, ICRS", almanac.step9.directionIcrs);
    Serial.println("Step 10");
    dump_direction("Precessed and nutated direction", almanac.step10.directionOfDate);
    Serial.println("Step 11");
    dump_location("Ground position, geocentric latitude and east longitude", almanac.step11.groundLocation);
}


void serial_dump_observation(const observation_t &observation) {
    const timepoint_t &time = observation.step0.timepoint;

    Serial.println("Observation, step 0: as entered");
    Serial.printf("Body %u, state %d\n", (unsigned) observation.step0.body, (int) observation.state);
    Serial.printf("%04lu-%02lu-%02lu %02lu:%02lu:%02lu UTC\n", (unsigned long) time.year, (unsigned long) time.month,
                  (unsigned long) time.day, (unsigned long) time.hour, (unsigned long) time.minute,
                  (unsigned long) time.second);
    dump_angle("Sextant altitude", observation.step0.rawSight);
    Serial.printf("Limb %d, height of eye %.2f m\n", (int) observation.step0.limb, observation.step0.heightOfEye);
    dump_angle("Index compensation", observation.step0.indexCompensation);
    dump_location("Observer, geocentric latitude and east longitude", observation.step0.observerLocation);

    Serial.println("Step 1: almanac");
    dump_location("Ground position, geocentric latitude and east longitude",
                  observation.step1.almanac.step11.groundLocation);
    dump_angle("True azimuth", observation.step1.almanac.step0.trueAzimuth);
    Serial.println("Step 2");
    dump_angle("Instrument error corrected", observation.step2.instrumentErrorCorrectedSight);
    Serial.println("Step 3");
    dump_angle("Dip", observation.step3.dip);
    dump_angle("Astronomical horizon altitude", observation.step3.astronomicalHorizonAltitude);
    Serial.println("Step 4");
    dump_angle("Refraction", observation.step4.refraction);
    dump_angle("Unrefracted altitude", observation.step4.unrefractedAltitude);
    Serial.println("Step 5");
    dump_angle("Body centre altitude", observation.step5.bodyCenterAltitude);
    Serial.println("Step 6");
    dump_angle("Geocentric altitude", observation.step6.geocentricAltitude);
    Serial.println("Step 7");
    dump_angle("Zenith angle", observation.step7.zenithAngle);
    Serial.println("Step 8");
    Serial.printf("Run to the fix %.3f nm, course %.1f\n", observation.step0.runDistance,
                  rad2deg(observation.step0.runCourse));
    dump_location("Ground position moved on to the fix", observation.step8.groundLocation);
}


void serial_dump_horizon(const horizon_position_t &position) {
    Serial.println("Horizon position, of the centre");
    dump_angle("True azimuth", position.azimuth);
    dump_angle("Geometric altitude", position.geometricAltitude);

    if (!position.observable) {
        Serial.println("Not observable, more than a degree below the horizon");
        return;
    }

    dump_angle("Refraction", position.refraction);
    dump_angle("Apparent altitude", position.apparentAltitude);
    dump_angle("Dip", position.dip);
    dump_angle("Sextant altitude", position.sextantAltitude);
}
