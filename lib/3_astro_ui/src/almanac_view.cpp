#include "stars_ui.h"
#include <angles.h>
#include <astro_logging.h>
#include <device_clock.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <persistence.h>
#include <stars_calc.h>
#include <stars_horizon.h>


void AlmanacView::setBody(const uint8_t b) {
    body = b;
}

void AlmanacView::enter() {
    screen.clearScreen();
    screen.canvas->println("Almanac");

    computeBody();

    screen.update();
}

// The name, the right ascension and declination of date, and, with the origin known, where to find the body from it
void AlmanacView::computeBody() {
    almanac_t almanac;

    step0_set_time_body(&almanac, get_now(), body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state == almanac_t::ERROR) {
        LOG_ERROR("ER0501", "Error calculating position");
        screen.canvas->println("Error calculating position");
        return;
    }

    if (almanac.state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0502", "State machine stuck");
        screen.canvas->println("State machine stuck");
        return;
    }

    serial_dump_almanac(almanac);

    double hours = 0;
    double degrees = 0;
    right_ascension_declination(almanac.step10.directionOfDate, &hours, &degrees);

    char rightAscension[24];
    char declination[24];
    format_hms(rightAscension, sizeof(rightAscension), hours);
    format_dms(declination, sizeof(declination), degrees);

    screen.canvas->println(starNames.getName(body).buffer);
    screen.canvas->printf("RA  %s\n", rightAscension);
    // The last line of the screen ends without a newline, which would scroll it
    screen.canvas->printf("Dec %s", declination);

    const position_p origin = Persistence.getOrigin();

    if (origin.provenance == NOT_SET) {
        return;
    }

    // Moves the almanac to the origin: the right ascension and declination above stay the geocentric ones
    horizon_position_t horizon;
    const bool horizonFound =
        compute_horizon_position(&almanac, origin.position.location, Persistence.getHeightOfEye(), &horizon);

    if (!horizonFound) {
        LOG_ERROR("ER0532", "Azimuth and altitude could not be calculated at the origin");
        screen.canvas->print("\nNo Az/Alt at origin");
        return;
    }

    serial_dump_horizon(horizon);

    if (!horizon.observable) {
        screen.canvas->print("\nNot observable,\nbelow the horizon");
        return;
    }

    // As a course, to a tenth of a degree, as a compass reads it. Rounded before it is kept in [0, 360), so that 359.96
    // shows as 0.0. Undefined at a pole
    char azimuth[24] = "undefined";

    if (!isnan(horizon.azimuth)) {
        snprintf(azimuth, sizeof(azimuth), "%.1f deg", fmod(round(rad2deg(horizon.azimuth) * 10), 3600) / 10);
    }

    // The sextant altitude: what the eye sees above the sea horizon, at the height of eye
    char altitude[24];
    format_dms(altitude, sizeof(altitude), rad2deg(horizon.sextantAltitude));

    screen.canvas->printf("\nAz  %s\n", azimuth);
    screen.canvas->printf("Alt %s", altitude);
}
