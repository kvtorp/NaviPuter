#include "device_ui.h"
#include <angles.h>
#include <stars_test.h>
#include <stars_types.h>
#include <ephemeris_files.h>
#include <logging.h>


void AlmanacTest::enter() {
    screen.clearScreen();

    printBody(SOLAR_VENUS);
    printBody(SOLAR_MARS);
    printBody(SOLAR_JUPITER);
    printBody(SOLAR_MOON);

    screen.update();
}

// The name and right ascension on one line, the declination on the next
void AlmanacTest::printBody(const uint8_t body) {
    Vector3D direction = {};
    const bool computed = test_almanac(body, &direction);

    if (!computed) {
        screen.canvas->printf("%s failed\n", starNames.getName(body).buffer);
        return;
    }

    double hours = 0;
    double degrees = 0;
    right_ascension_declination(direction, &hours, &degrees);

    char rightAscension[24];
    char declination[24];
    format_hms(rightAscension, sizeof(rightAscension), hours);
    format_dms(declination, sizeof(declination), degrees);

    // Eight lines scroll the first body off the screen: Serial has them all
    const file_string name = starNames.getName(body);
    LOG_STATUS("Almanac test %s: RA %s, Dec %s", name.buffer, rightAscension, declination);

    screen.canvas->printf("%.3s %s\n    %s\n", name.buffer, rightAscension, declination);
}


void CheckStarFiles::enter() {
    screen.clearScreen();
    screen.canvas->println("Checking files...");
    screen.update();

    const file_check_counts_t counts = check_star_files();

    screen.clearScreen();
    screen.canvas->println("File check");
    screen.canvas->printf("%d OK\n", counts.ok);
    screen.canvas->printf("%d absent\n", counts.absent);
    screen.canvas->printf("%d bad\n", counts.bad);
    screen.canvas->println("Details on Serial");
    screen.update();
}
