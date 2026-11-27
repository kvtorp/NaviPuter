//
// Created by kvtor on 25/09/2026.
//
#include "stars_base.h"
#include "stars_persistence.h"
#include "stars_calc.h"
#include "stars_ui.h"
#include <Arduino.h>
#include "angles.h"

void serial_dump_observation(const almanac_t &observation) {

    Serial.println("Step 0");
    Serial.println("JD of observation");
    Serial.println(observation.step0.timepoint.julianDate, 6);
    Serial.println(observation.step0.timepoint.julianDay);
    Serial.println(observation.step0.timepoint.julianDateFraction, 8);
    Serial.println("Earth attitude");
    Serial.print("x ( ");
    Serial.print(observation.step0.equinoxXAxis.x, 6);
    Serial.print(", ");
    Serial.print(observation.step0.equinoxXAxis.y, 6);
    Serial.print(", ");
    Serial.print(observation.step0.equinoxXAxis.z, 6);
    Serial.println(")");
    Serial.println();
    Serial.print("y ( ");
    Serial.print(observation.step0.equatorYAxis.x, 6);
    Serial.print(", ");
    Serial.print(observation.step0.equatorYAxis.y, 6);
    Serial.print(", ");
    Serial.print(observation.step0.equatorYAxis.z, 6);
    Serial.println(")");
    Serial.println();
    Serial.print("z ( ");
    Serial.print(observation.step0.celestialPoleZAxis.x, 6);
    Serial.print(", ");
    Serial.print(observation.step0.celestialPoleZAxis.y, 6);
    Serial.print(", ");
    Serial.print(observation.step0.celestialPoleZAxis.z, 6);
    Serial.println(")");

    Serial.print("|x| = ");
    Serial.println(norm(observation.step0.equinoxXAxis), 8);
    Serial.print("|y| = ");
    Serial.println(norm(observation.step0.equatorYAxis), 8);
    Serial.print("|z| = ");
    Serial.println(norm(observation.step0.celestialPoleZAxis), 8);

    Vector3D v = cross(observation.step0.equinoxXAxis, observation.step0.equatorYAxis);
    Serial.print("x cross y = ( ");
    Serial.print(v.x, 6);
    Serial.print(", ");
    Serial.print(v.y, 6);
    Serial.print(", ");
    Serial.print(v.z, 6);
    Serial.println(")");
    Serial.print("|x cross y| = ");
    Serial.println(norm(v));
    Serial.print("|x cross y - z| = ");
    v = v - observation.step0.celestialPoleZAxis;
    Serial.println(norm(v), 8);


    Serial.println();


    Serial.println("Step 1");
    Serial.println("Earth position");
    Serial.print("x ");
    Serial.print(observation.step1.earthPosition.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step1.earthPosition.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step1.earthPosition.z, 6);
    Serial.println();
    Serial.println();
    Serial.println("Step 2");
    Serial.println("Position at observation");
    Serial.print("x ");
    Serial.print(observation.step2.preLightPosition.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step2.preLightPosition.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step2.preLightPosition.z, 6);
    Serial.println();
    Serial.println("Naive distance");
    Serial.println(observation.step2.distance);
    Serial.println();
    Serial.println("Step 3");
    Serial.println("Light hesitation");
    Serial.print((observation.step0.timepoint.julianDate - observation.step3.timepoint.julianDate) * 24 * 60, 2);
    Serial.println(" min");
    Serial.println();
    Serial.println("Step 5");
    Serial.println("Light speed compensated position");
    Serial.print("x ");
    Serial.print(observation.step5.position.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step5.position.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step5.position.z, 6);
    Serial.println();
    Serial.println("Step 8");
    Serial.println("Direction from observer");
    Serial.print("x ");
    Serial.print(observation.step8.direction.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step8.direction.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step8.direction.z, 6);
    Serial.println();
    Serial.println(observation.step8.distance, 6);
    Serial.println();
    Serial.println("Step 9");
    Serial.println("Aberrated direction");
    Serial.print("x ");
    Serial.print(observation.step9.directionIcrs.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step9.directionIcrs.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step9.directionIcrs.z, 6);
    Serial.println();

    double latitude = rad2deg(asin(observation.step9.directionIcrs.z));
    double longitude = rad2deg(atan2(observation.step9.directionIcrs.y, observation.step9.directionIcrs.x));
    int degrees, hours, minutes;
    double seconds;

    longitude = longitude / 15;
    hours = int(longitude);
    longitude = longitude - hours;
    longitude = longitude * 60;
    if (longitude < 0)
        longitude+= 360;

    minutes = int(longitude);
    longitude = longitude - minutes;
    seconds = longitude * 60;

    Serial.print(hours);
    Serial.print(" h ");
    Serial.print(minutes);
    Serial.print(" m ");
    Serial.println(seconds);

    degrees = int(latitude);
    latitude = abs(latitude) - abs(degrees);
    latitude = latitude * 60;
    minutes = int(latitude);
    latitude = latitude - minutes;
    seconds = latitude * 60;

    Serial.print(degrees);
    Serial.print(" d ");
    Serial.print(minutes);
    Serial.print(" m ");
    Serial.println(seconds);

    Serial.println("Step 10");
    Serial.println("Precessed and Nutated direction");
    latitude = rad2deg(asin(observation.step10.directionOfDate.z));
    longitude = rad2deg(atan2(observation.step10.directionOfDate.y, observation.step10.directionOfDate.x));

    if (longitude < 0)
        longitude+= 360;

    longitude = longitude / 15;
    hours = int(longitude);
    longitude = longitude - hours;
    longitude = longitude * 60;
    minutes = int(longitude);
    longitude = longitude - minutes;
    seconds = longitude * 60;

    Serial.print(hours);
    Serial.print(" h ");
    Serial.print(minutes);
    Serial.print(" m ");
    Serial.println(seconds);

    degrees = int(latitude);
    latitude = abs(latitude) - abs(degrees);
    latitude = latitude * 60;
    minutes = int(latitude);
    latitude = latitude - minutes;
    seconds = latitude * 60;

    Serial.print(degrees);
    Serial.print(" d ");
    Serial.print(minutes);
    Serial.print(" m ");
    Serial.println(seconds);

    Serial.println("Step 11");
    Serial.println("Geographic position, geocentric latitude and east longitude, degrees");
    Serial.println(rad2deg(asin(observation.step11.groundLocation.z)), 6);
    Serial.println(rad2deg(atan2(observation.step11.groundLocation.y, observation.step11.groundLocation.x)), 6);
}


void AlmanacTest::display() {
    keys.setListener(this);
    screen.clearScreen();
//    screen.canvas->println("Almanac test");
//    screen.update();

    compute_body(SOLAR_VENUS);
    compute_body(SOLAR_MARS);
    compute_body(SOLAR_JUPITER);
    compute_body(SOLAR_MOON);

    screen.update();
}

void AlmanacTest::compute_body(const uint8_t body) {
    almanac_t observation;
    timepoint_t t;
    t.year = 2026;
    t.month = 9;
    t.day = 13;
    t.hour = 22;
    t.minute = 0;
    t.second = 0;

    step0_set_time_body(&observation, t, body, { .x = 0, .y = 0, .z = 0 });

    unsigned long tst = micros();

    for (int i = 0; i < calculate_sky_position.length; i++) {
        calculate_sky_position.bullets[i](&observation);
        if (observation.state == observation.ERROR) {
            screen.canvas->println("Error calculating position");
            return;
        }
    }

    if (observation.state != observation.COMPLETE) {
        screen.canvas->println("State machine stuck");
        return;
    }

    // rad2deg() multiplies by 57.295779513082320876798154814105
    double latitude = rad2deg(asin(observation.step9.directionIcrs.z));
    double longitude = rad2deg(atan2(observation.step9.directionIcrs.y, observation.step9.directionIcrs.x));

    if (longitude < 0) {
        longitude+= 360;
    }

    int degrees, hours, minutes;
    double seconds;

    longitude = longitude / 15;
    hours = int(longitude);
    longitude = longitude - hours;
    longitude = longitude * 60;
    minutes = int(longitude);
    longitude = longitude - minutes;
    seconds = longitude * 60;

    screen.canvas->print(hours);
    screen.canvas->print("h ");
    screen.canvas->print(minutes);
    screen.canvas->print(" ");
    screen.canvas->println(seconds);

    degrees = int(latitude);
    latitude = abs(latitude) - abs(degrees);
    latitude = latitude * 60;
    minutes = int(latitude);
    latitude = latitude - minutes;
    seconds = latitude * 60;

    screen.canvas->print(degrees);
    screen.canvas->print("d ");
    screen.canvas->print(minutes);
    screen.canvas->print(" ");
    screen.canvas->println(seconds);


}

void CheckStarFiles::display() {
    int starCatalogue = open(ASTRO_STAR_CATALOGUE, O_RDONLY);

    StarCatalogueHeader catalogueHeader = StarCatalogueHeader();
    StarCatalogueRecord catalogueRecord = StarCatalogueRecord();

    catalogueHeader.setFileDescriptor(starCatalogue);
    catalogueRecord.setFileDescriptor(starCatalogue);

    keys.setListener(this);
    screen.clearScreen();
    screen.canvas->println("Star file health");
    screen.update();

    if (starCatalogue < 0) {
        screen.canvas->println("No star catalogue");
        screen.update();
        return;
    }

    screen.canvas->println("Star catalogue found");
    screen.update();

    unsigned long runtime = micros();

    catalogueHeader.read();

    if (catalogueHeader.getState() != RecordState::Synced) {
        close(starCatalogue);
        screen.canvas->println("Star catalogue header could not be read");
        screen.update();
        return;
    }

    if (catalogueHeader.getFileType() != FILE_TYPE_STAR_CATALOGUE) {
        close(starCatalogue);
        screen.canvas->println("Star catalogue file is not a star catalogue");
        screen.update();
        return;
    }

    int numberOfStars = catalogueHeader.getNumStars();

    for (int i = 0; i < numberOfStars; i++) {
        catalogueRecord.reset();
        catalogueRecord.readNext();
        if (catalogueRecord.getState() != RecordState::Synced) {
            close(starCatalogue);
            screen.canvas->println("Star catalogue record could not be read");
            screen.canvas->println(i);
            screen.update();
            return;
        }
    }

    screen.canvas->println("Star catalogue file checked out");
    runtime = micros() - runtime;
    screen.canvas->println(runtime);


    close(starCatalogue);

    screen.update();

    /*****************************/
    int starPositions = open(ASTRO_STAR_EPHEMERIS, O_RDONLY);

    if (starPositions < 0) {
        screen.canvas->println("No star positions");
        screen.update();
        return;
    }

    StarPositionsHeader positionHeader = StarPositionsHeader();
    StarPositionsRecord positionsRecord = StarPositionsRecord(positionHeader);

    positionHeader.setFileDescriptor(starPositions);
    positionsRecord.setFileDescriptor(starPositions);

    screen.canvas->println("Star positions found");
    screen.update();

    runtime = micros();

    positionHeader.read();

    if (positionHeader.getState() != RecordState::Synced) {
        close(starPositions);
        screen.canvas->println("Star positions header could not be read");
        screen.update();
        return;
    }


    if (positionHeader.getFileType() != FILE_TYPE_STAR_POSITIONS) {
        close(starPositions);
        screen.canvas->println("Star positions file is not a star positions file");
        screen.update();
        return;
    }

    numberOfStars = positionHeader.getNumStars();
    uint8_t numberOfYears = positionHeader.getNumYears();

    for (int i = 0; i < numberOfStars; i++) {
        for (int j = 0; j < numberOfYears; j++) {
            positionsRecord.reset();
            positionsRecord.readRecord(STAR(i), j);
            if (positionsRecord.getState() != RecordState::Synced) {
                close(starPositions);
                screen.canvas->println("Star position record could not be read");
                screen.canvas->println(i);
                screen.canvas->println(j);
                screen.update();
                return;
            }
        }
    }

    screen.canvas->println("Star positions file checked out");
    runtime = micros() - runtime;
    screen.canvas->println(runtime);

    close(starPositions);

    /*****************************/

    int planets = open(ASTRO_SOLAR_SYSTEM_EPHEMERIS, O_RDONLY);

    if (planets < 0) {
        screen.canvas->println("No planet positions");
        screen.update();
        return;
    }

    PlanetsHeader planetsHeader = PlanetsHeader();
    PlanetsRecord planetsRecord = PlanetsRecord(planetsHeader);

    planetsHeader.setFileDescriptor(planets);
    planetsRecord.setFileDescriptor(planets);

    screen.canvas->println("Planet positions found");
    screen.update();

    runtime = micros();

    planetsHeader.read();

    if (planetsHeader.getState() != RecordState::Synced) {
        close(planets);
        screen.canvas->println("Planets positions header could not be read");
        screen.update();
        return;
    }

    if (planetsHeader.getFileType() != FILE_TYPE_SOLAR_EPHEMERIS) {
        close(planets);
        screen.canvas->println("Planet positions file is not a planet positions file");
        screen.update();
        return;
    }

    uint32_t startDay = planetsHeader.getJulianStart();
    uint16_t numberOfDays = planetsHeader.getNumDays();

    for (int i = 0; i < 8; i++) {
        for (int j = 0; j < numberOfDays; j++) {
            planetsRecord.reset();
            planetsRecord.readRecord(i, j);
            if (planetsRecord.getState() != RecordState::Synced) {
                close(planets);
                screen.canvas->println("Planet position record could not be read");
                screen.canvas->println(i);
                screen.canvas->println(j);
                screen.update();
                return;
            }
        }
    }

    screen.canvas->println("Planet positions file checked out");
    runtime = micros() - runtime;
    screen.canvas->println(runtime);
    screen.update();

    close(planets);
}
