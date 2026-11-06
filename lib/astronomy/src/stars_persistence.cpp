//
// Created by kvtor on 03/11/2026.
//


#include "stars_persistence.h"

SolarSystemEphemeris::SolarSystemEphemeris() : header(), record(header) {
}


void SolarSystemEphemeris::begin() {
    state = RecordState::Corrupt;

    Serial.println("SSB01");

    // TODO: Here could go logic to choose the best file
    fileDescriptor = open(ASTRO_SOLAR_SYSTEM_EPHEMERIS, O_RDONLY);

    Serial.println("SSB02");

    if (fileDescriptor < 0) {
        Serial.println("No planet positions");
        return;
    }

    Serial.println("SSB03");

    header.setFileDescriptor(fileDescriptor);
    Serial.println("SSB04");
    record.setFileDescriptor(fileDescriptor);

    Serial.println("SSB05");
    header.reset();
    Serial.println("SSB06");
    record.reset();
    Serial.println("SSB07");

    header.read();
    Serial.println("SSB08");

    if (header.getState() != RecordState::Synced) {
        close(fileDescriptor);
        Serial.println("Planets positions header could not be read");
        return;
    }

    if (header.getFileType() != 1) {
        close(fileDescriptor);
        Serial.println("Planet positions file is not a planet positions file");
        return;
    }
    Serial.println("SSB09");

    state = RecordState::Synced;
}

void SolarSystemEphemeris::end() {
    close(fileDescriptor);
    fileDescriptor = -1;
    state = RecordState::Empty;
}

void SolarSystemEphemeris::getCoefficients(const uint8_t body, const timepoint_t timepoint, coefficient_result *result) {
    bool lazy = false;

    Serial.println("SS01");

    *result = {};
    result->state = RecordState::Empty;

    Serial.println("SS02");

    if (!IS_SOLAR(body)) {
        Serial.println("SS03");
    result->state = RecordState::OutOfBounds;
        return;
    }

    Serial.println("SS04");
    if (state == RecordState::Empty) {
    Serial.println("SS05");
        begin();
        lazy = true;
    }

    Serial.println("SS06");

    if (state == RecordState::Corrupt) {
        Serial.println("SS07");
    result->state = RecordState::Corrupt;
        return;
    }

    Serial.println("SS08");
    const uint32_t startDay = header.getJulianStart();
    Serial.println("SS09");
    const uint16_t numberOfDays = header.getNumDays();
    Serial.println("SS10");

    if (timepoint.julianDay < startDay || timepoint.julianDay > startDay + numberOfDays - 1) {
        if (lazy)
            end();

        Serial.println("SS11");

        result->state = RecordState::OutOfBounds;

        // TODO This would be a great point to find a better file
        Serial.println("Date outside file range");
        Serial.println(timepoint.julianDay);
        Serial.println(startDay);
        Serial.println(numberOfDays);
        return;
    }

    Serial.println("SS12");
    record.reset();
    record.readRecord(body, timepoint.julianDay - startDay);

    Serial.println("SS13");
    if (lazy)
        end();

    Serial.println("SS14");
    if (record.getState() != RecordState::Synced) {
    Serial.println("SS15");
        // TODO This would be a great point to find a better file
        state = RecordState::Corrupt;
        result->state = RecordState::Corrupt;
        Serial.println("Record read failed");
        return;
    }

    Serial.println("SS16");
    for (int i = 0; i <= CHEBYSHEV_DEGREE; i++) {
    Serial.println("SS17");
        result->coefficients.xCoefficients[i] = record.getXCoefficient(i);
        result->coefficients.yCoefficients[i] = record.getYCoefficient(i);
        result->coefficients.zCoefficients[i] = record.getZCoefficient(i);
    }

    Serial.println("SS18");
    result->state = RecordState::Synced;
}


SolarSystemEphemeris solarSystemEphemeris = SolarSystemEphemeris();


StarPositions::StarPositions() : header(), record(header) {
}


void StarPositions::begin() {
    state = RecordState::Corrupt;

    // TODO: Here could go logic to choose the best file
    fileDescriptor = open(ASTRO_STAR_EPHEMERIS, O_RDONLY);

    if (fileDescriptor < 0) {
        Serial.println("No star positions");
        return;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);

    header.reset();
    record.reset();

    header.read();

    if (header.getState() != RecordState::Synced) {
        close(fileDescriptor);
        Serial.println("Star positions header could not be read");
        return;
    }

    if (header.getFileType() != 1) {
        close(fileDescriptor);
        Serial.println("Star positions file is not a star positions file");
        return;
    }

    state = RecordState::Synced;
}

void StarPositions::end() {
    close(fileDescriptor);
    fileDescriptor = -1;
    state = RecordState::Empty;
}

position_result StarPositions::getPosition(uint8_t star, uint32_t year) {
    position_result result = {};
    bool lazy = false;

    result = {};
    result.state = RecordState::Corrupt;

    if (!IS_STAR(star)) {
        Serial.println("Body is not a star");
        return result;
    }

    if (state == RecordState::Empty) {
        begin();
        lazy = true;
    }

    if (state == RecordState::Corrupt) {
        return result;
    }

    result.state = RecordState::OutOfBounds;

    const uint8_t numberOfStars = header.getNumStars();
    const uint32_t startYear = header.getStartYear();
    const uint8_t numberOfYears = header.getNumYears();

    if (STAR_INDEX(star) >= numberOfStars) {
        if (lazy)
            end();

        Serial.println("Star not in position file");
        return result;
    }

    if (startYear > year) {
        if (lazy)
            end();

        Serial.println("Year before start of position file");
        return result;
    }

    if (year > startYear + numberOfYears - 1) {
        if (lazy)
            end();

        Serial.println("Year after end of position file");
        return result;
    }

    result.state = RecordState::Corrupt;

    record.reset();
    record.readRecord(star, year - startYear);

    if (lazy)
        end();

    if (record.getState() != RecordState::Synced) {
        // TODO This would be a great point to find a better file
        result.state = RecordState::Corrupt;
        Serial.println("Record read failed");
        return result;
    }

    result.state = RecordState::Synced;
    result.direction = {.x = record.getX(), .y = record.getY(), .z = record.getZ()};
    result.distance = record.getDistance();

    return result;
}

StarPositions starPositions = StarPositions();