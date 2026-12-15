#include "stars_ui.h"
#include <angles.h>
#include <astro_logging.h>
#include <device_clock.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <persistence.h>
#include <places.h>
#include <stars_calc.h>
#include <stars_horizon.h>


void AlmanacView::setBody(const uint8_t b) {
    body = b;
}

void AlmanacView::enter() {
    screen.clearScreen();
    screen.println("Almanac");

    computeBody();

    screen.update();
}

// The name, the GHA, declination and right ascension of date, and, with the origin known, where to find the body from
// it. Angles as the instrument takes them: the sextant and the chart d°mm.m', the compass a tenth of a degree
void AlmanacView::computeBody() {
    almanac_t almanac;

    step0_set_time_body(&almanac, get_now(), body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state == almanac_t::ERROR) {
        LOG_ERROR("ER0501", "Error calculating position");
        screen.println("Error calculating position");
        return;
    }

    if (almanac.state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0502", "State machine stuck");
        screen.println("State machine stuck");
        return;
    }

    serial_dump_almanac(almanac);

    double hours = 0;
    double degrees = 0;
    right_ascension_declination(almanac.step10.directionOfDate, &hours, &degrees);

    // The Greenwich hour angle: westward from Greenwich to the body's ground point
    const Vector3D &ground = almanac.step11.groundLocation;
    const double greenwich = rad2deg(-atan2(ground.y, ground.x));

    char hourAngle[24];
    char declination[24];
    char rightAscension[24];
    format_dm(hourAngle, sizeof(hourAngle), greenwich < 0 ? greenwich + 360 : greenwich);
    format_dm(declination, sizeof(declination), fabs(degrees));
    format_hm(rightAscension, sizeof(rightAscension), hours);

    screen.println(starNames.getName(body).buffer);
    screen.printf("GHA %s\n", hourAngle);
    screen.printf("Dec %s %c\n", declination, degrees < 0 ? 'S' : 'N');
    // The last line of the screen ends without a newline, which would scroll it
    screen.printf("RA  %s", rightAscension);

    const position_p origin = places.origin();

    if (origin.provenance == NOT_SET) {
        return;
    }

    // Moves the almanac to the origin: the right ascension and declination above stay the geocentric ones
    horizon_position_t horizon;
    const bool horizonFound =
        compute_horizon_position(&almanac, origin.position.location, Persistence.getHeightOfEye(), &horizon);

    if (!horizonFound) {
        LOG_ERROR("ER0532", "Azimuth and altitude could not be calculated at the origin");
        screen.print("\nNo Az/Alt at origin");
        return;
    }

    serial_dump_horizon(horizon);

    if (!horizon.observable) {
        screen.print("\nNot observable,\nbelow the horizon");
        return;
    }

    // As a compass reads it; undefined at a pole
    char azimuth[24];
    format_bearing(azimuth, sizeof(azimuth), rad2deg(horizon.azimuth));

    // The sextant altitude: what the eye sees above the sea horizon, at the height of eye, to set the sextant to
    char altitude[24];
    format_dm(altitude, sizeof(altitude), rad2deg(horizon.sextantAltitude));

    screen.printf("\nAz  %s\n", azimuth);
    screen.printf("Alt %s", altitude);
}
