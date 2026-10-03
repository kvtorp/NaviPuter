//
// Created by kvtor on 25/09/2026.
//
#include "stars.h"

#include "angles.h"

static const char *ASTRO_TOP_DIR PROGMEM = "/navi";
static const char *ASTRO_SOLAR_SYSTEM_EPHEMERIS PROGMEM = "/navi/solar.bin";
static const char *ASTRO_STAR_EPHEMERIS PROGMEM = "/navi/stars.bin";
static const char *ASTRO_STAR_CATALOGUE PROGMEM = "/navi/star-catalog.bin";

void serial_dump_observation(const observation_t &observation) {

    Serial.println("Step 0");
    Serial.println("JD of observation");
    Serial.println(observation.step0.timepoint.julianDate, 6);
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
    Serial.println("Direction from E");
    Serial.print("x ");
    Serial.print(observation.step5.direction.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step5.direction.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step5.direction.z, 6);
    Serial.println();
    Serial.println(observation.step5.distance, 6);
    Serial.println();
    Serial.println("Step 6");
    Serial.println("Aberrated direction");
    Serial.print("x ");
    Serial.print(observation.step6.direction.x, 6);
    Serial.print(" y ");
    Serial.print(observation.step6.direction.y, 6);
    Serial.print(" z ");
    Serial.print(observation.step6.direction.z, 6);
    Serial.println();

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
    observation_t observation;
    timepoint_t t;
    t.year = 2026;
    t.month = 9;
    t.day = 13;
    t.hour = 22;
    t.minute = 0;
    t.second = 0;

    step0_set_time_body(&observation, t, body);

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
    double latitude = rad2deg(asin(observation.step6.direction.z));
    double longitude = rad2deg(atan2(observation.step6.direction.y, observation.step6.direction.x));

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
    StarCatalogueHeader catalogueHeader = StarCatalogueHeader();
    StarCatalogueRecord catalogueRecord = StarCatalogueRecord();
    StarPositionsHeader positionHeader = StarPositionsHeader();
    StarPositionsRecord positionsRecord = StarPositionsRecord();
    PlanetsHeader planetsHeader = PlanetsHeader();
    PlanetsRecord planetsRecord = PlanetsRecord();

    keys.setListener(this);
    screen.clearScreen();
    screen.canvas->println("Star file health");
    screen.update();

    if (!SD.exists(ASTRO_TOP_DIR)) {
        SD.mkdir(ASTRO_TOP_DIR);
    }

    File catalogue = SD.open(ASTRO_STAR_CATALOGUE, FILE_READ);

    if (!catalogue) {
        screen.canvas->println("No star catalogue");
        screen.update();
        return;
    }

    screen.canvas->println("Star catalogue found");
    screen.update();

    UbxChecksum fileChecksum = UbxChecksum();
    unsigned long runtime = micros();

    if (!catalogueHeader.read(catalogue)) {
        catalogue.close();
        screen.canvas->println("Star catalogue header could not be read");
        screen.update();
        return;
    }

    fileChecksum.update(catalogueHeader.buffer, StarCatalogueHeader::bufferLength);

    if (catalogueHeader.getFileType() != 2) {
        catalogue.close();
        screen.canvas->println("Star catalogue file is not a star catalogue");
        screen.update();
        return;
    }

    int numberOfStars = catalogueHeader.getNumStars();

    for (int i = 0; i < numberOfStars; i++) {
        if (!catalogueRecord.read(catalogue)) {
            catalogue.close();
            screen.canvas->println("Star catalogue record could not be read");
            screen.canvas->println(i);
            screen.update();
            return;
        }

        fileChecksum.update(catalogueRecord.buffer, StarCatalogueRecord::bufferLength);
    }

    if (!fileChecksum.check(catalogue.read(), catalogue.read())) {
        catalogue.close();
        screen.canvas->println("Star catalogue file checksum did not check");
        screen.update();
        return;
    }

    screen.canvas->println("Star catalogue file checked out");
    runtime = micros() - runtime;
    screen.canvas->println(runtime);


    catalogue.close();

    screen.update();

    /*****************************/


    File positions = SD.open(ASTRO_STAR_EPHEMERIS, FILE_READ);

    if (!positions) {
        screen.canvas->println("No star positions");
        screen.update();
        return;
    }

    screen.canvas->println("Star positions found");
    screen.update();

    fileChecksum.reset();
    runtime = micros();

    if (!positionHeader.read(positions)) {
        positions.close();
        screen.canvas->println("Star positions header could not be read");
        screen.update();
        return;
    }

    fileChecksum.update(positionHeader.buffer, StarPositionsHeader::bufferLength);

    if (positionHeader.getFileType() != 3) {
        positions.close();
        screen.canvas->println("Star positions file is not a star positions file");
        screen.update();
        return;
    }

    numberOfStars = positionHeader.getNumStars();
    uint8_t numberOfYears = positionHeader.getNumYears();

    for (int i = 0; i < numberOfStars; i++) {
        for (int j = 0; j < numberOfYears; j++) {
            if (!positionsRecord.read(positions)) {
                positions.close();
                screen.canvas->println("Star position record could not be read");
                screen.canvas->println(i);
                screen.canvas->println(j);
                screen.update();
                return;
            }
            fileChecksum.update(positionsRecord.buffer, StarPositionsRecord::bufferLength);
        }
    }

    if (!fileChecksum.check(positions.read(), positions.read())) {
        positions.close();
        screen.canvas->println("Star positions file checksum did not check");
        screen.update();
        return;
    }

    screen.canvas->println("Star positions file checked out");
    runtime = micros() - runtime;
    screen.canvas->println(runtime);

    positions.close();

    /*****************************/


    File planets = SD.open(ASTRO_SOLAR_SYSTEM_EPHEMERIS, FILE_READ);

    if (!planets) {
        screen.canvas->println("No planet positions");
        screen.update();
        return;
    }

    screen.canvas->println("Planet positions found");
    screen.update();

    fileChecksum.reset();
    runtime = micros();

    if (!planetsHeader.read(planets)) {
        planets.close();
        screen.canvas->println("Planets positions header could not be read");
        screen.update();
        return;
    }

    fileChecksum.update(planetsHeader.buffer, PlanetsHeader::bufferLength);

    if (planetsHeader.getFileType() != 1) {
        planets.close();
        screen.canvas->println("Planet positions file is not a planet positions file");
        screen.update();
        return;
    }

    uint32_t startDay = planetsHeader.getJulianStart();
    uint16_t numberOfDays = planetsHeader.getNumDays();
    Serial.println(startDay);
    Serial.println(numberOfDays);

    for (int i = 0; i < 8; i++) {
        Serial.println(i);
        for (int j = 0; j < numberOfDays; j++) {
            if (!planetsRecord.read(planets)) {
                planets.close();
                screen.canvas->println("Planet position record could not be read");
                screen.canvas->println(i);
                screen.canvas->println(j);
                screen.update();
                return;
            }
            fileChecksum.update(planetsRecord.buffer, PlanetsRecord::bufferLength);
        }
    }

    if (!fileChecksum.check(planets.read(), planets.read())) {
        planets.close();
        screen.canvas->println("Planet positions file checksum did not check");
        screen.update();
        return;
    }

    screen.canvas->println("Planet positions file checked out");
    runtime = micros() - runtime;
    screen.canvas->println(runtime);

    planets.close();

    // Random reading
    planets = SD.open(ASTRO_SOLAR_SYSTEM_EPHEMERIS, FILE_READ);
    fileChecksum.reset();
    runtime = micros();
    screen.update();


    planetsHeader.read(planets);

    startDay = planetsHeader.getJulianStart();
    numberOfDays = planetsHeader.getNumDays();

    for (int j = 0; j < numberOfDays; j++) {
        if (j % 10 == 0)
            Serial.println(j);
        for (int i = 0; i < 8; i++) {
            // Offset for the header, plus
            // Offset for the size of a body's block of data = skipped blocks * number of days * size of a day's records
            // Offset for current day
            planets.seek(
                (PlanetsHeader::bufferLength + i * numberOfDays * PlanetsRecord::bufferLength) + j *
                PlanetsRecord::bufferLength);
            if (!planetsRecord.read(planets)) {
                planets.close();
                screen.canvas->println("Unaligned read");
                screen.update();
                return;
            }
        }
    }

    runtime = micros() - runtime;
    screen.canvas->println(runtime);

    planets.close();


    screen.update();
}
