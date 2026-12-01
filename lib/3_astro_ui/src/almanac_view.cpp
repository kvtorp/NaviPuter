#include "stars_ui.h"
#include <angles.h>
#include <astro_logging.h>
#include <device_clock.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <stars_calc.h>


void AlmanacView::setBody(const uint8_t b) {
    body = b;
}

void AlmanacView::enter() {
    screen.clearScreen();
    screen.canvas->println("Almanac");

    computeBody();

    screen.update();
}

// The name, then the right ascension and declination of date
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
    screen.canvas->println(rightAscension);
    screen.canvas->println(declination);
}
