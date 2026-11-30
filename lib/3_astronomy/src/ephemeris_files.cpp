#include "ephemeris_files.h"

// Record bodies

void StarPositionsRecord::readRecord(uint8_t star, uint8_t yearIndex) {
    this->readAt( STAR_INDEX(star) * header->getNumYears() + yearIndex );

    if (this->getState() != RecordState::Synced) {
        LOG_ERROR("ER0301", "Star position record %u read failed", (unsigned) (STAR_INDEX(star) * header->getNumYears() + yearIndex));
        return;
    }

    if (STAR_INDEX(star) != getStarIndex() || yearIndex != getYearIndex()) {
        LOG_ERROR("ER0302", "Unaligned star position read");
        this->state = RecordState::Corrupt;
        return;
    }

    this->state = RecordState::Synced;

}


void PlanetsRecord::readRecord(uint8_t bodyIndex, uint16_t dayOffset) {
    this->readAt(bodyIndex * header->getNumDays() + dayOffset);

    if (this->state != RecordState::Synced) {
        return;
    }

    if (bodyIndex != getBodyIndex() || dayOffset != getDayOffset()) {
        LOG_ERROR("ER0303", "Unaligned planet position read");
        this->state = RecordState::Corrupt;
        return;
    }

    this->state = RecordState::Synced;
}


float PlanetsRecord::getXCoefficient(const int order) const {
    if (order < 0 || order > CHEBYSHEV_DEGREE) {
        return 0;
    }

    return getFloat(3 + order * sizeof(float));
}


float PlanetsRecord::getYCoefficient(const int order) const {
    if (order < 0 || order > CHEBYSHEV_DEGREE) {
        return 0;
    }

    return getFloat(3 + (8 + order) * sizeof(float));
}


float PlanetsRecord::getZCoefficient(const int order) const {
    if (order < 0 || order > CHEBYSHEV_DEGREE) {
        return 0;
    }

    return getFloat(3 + (16 + order) * sizeof(float));
}


// Files

SolarSystemEphemeris::SolarSystemEphemeris() : header(), record(header) {
}


void SolarSystemEphemeris::begin() {
    state = RecordState::Corrupt;

    // TODO: Here could go logic to choose the best file
    fileDescriptor = open(ASTRO_SOLAR_SYSTEM_EPHEMERIS, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0305", "No planet positions");
        return;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);

    header.reset();
    record.reset();

    header.read();

    if (header.getState() != RecordState::Synced) {
        close(fileDescriptor);
        LOG_ERROR("ER0306", "Planet positions header could not be read");
        return;
    }

    if (header.getFileType() != FILE_TYPE_SOLAR_EPHEMERIS) {
        close(fileDescriptor);
        LOG_ERROR("ER0307", "Planet positions file is not a planet positions file");
        return;
    }

    state = RecordState::Synced;
}

void SolarSystemEphemeris::end() {
    close(fileDescriptor);
    fileDescriptor = -1;
    state = RecordState::Empty;
}

void SolarSystemEphemeris::getCoefficients(const uint8_t body, const timepoint_t timepoint, coefficient_result *result) {
    bool lazy = false;

    *result = {};
    result->state = RecordState::Empty;

    if (!IS_SOLAR(body)) {
        result->state = RecordState::OutOfBounds;
        return;
    }

    if (state == RecordState::Empty) {
        begin();
        lazy = true;
    }

    if (state == RecordState::Corrupt) {
        result->state = RecordState::Corrupt;
        return;
    }

    const uint32_t startDay = header.getJulianStart();
    const uint16_t numberOfDays = header.getNumDays();

    if (timepoint.julianDay < startDay || timepoint.julianDay > startDay + numberOfDays - 1) {
        if (lazy)
            end();

        result->state = RecordState::OutOfBounds;

        // TODO This would be a great point to find a better file
        LOG_ERROR("ER0308", "Date outside planet file range: day %lu, file starts %lu and has %u days", (unsigned long) timepoint.julianDay, (unsigned long) startDay, (unsigned) numberOfDays);
        return;
    }

    record.reset();
    record.readRecord(body, timepoint.julianDay - startDay);

    if (lazy)
        end();

    if (record.getState() != RecordState::Synced) {
        // TODO This would be a great point to find a better file
        state = RecordState::Corrupt;
        result->state = RecordState::Corrupt;
        LOG_ERROR("ER0309", "Planet record read failed");
        return;
    }

    for (int i = 0; i <= CHEBYSHEV_DEGREE; i++) {
        result->coefficients.xCoefficients[i] = record.getXCoefficient(i);
        result->coefficients.yCoefficients[i] = record.getYCoefficient(i);
        result->coefficients.zCoefficients[i] = record.getZCoefficient(i);
    }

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
        LOG_ERROR("ER0310", "No star positions");
        return;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);

    header.reset();
    record.reset();

    header.read();

    if (header.getState() != RecordState::Synced) {
        close(fileDescriptor);
        LOG_ERROR("ER0311", "Star positions header could not be read");
        return;
    }

    if (header.getFileType() != FILE_TYPE_STAR_POSITIONS) {
        close(fileDescriptor);
        LOG_ERROR("ER0312", "Star positions file is not a star positions file");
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
        LOG_ERROR("ER0313", "Body is not a star");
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

        LOG_ERROR("ER0314", "Star not in position file");
        return result;
    }

    if (startYear > year) {
        if (lazy)
            end();

        LOG_ERROR("ER0315", "Year before start of position file");
        return result;
    }

    if (year > startYear + numberOfYears - 1) {
        if (lazy)
            end();

        LOG_ERROR("ER0316", "Year after end of position file");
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
        LOG_ERROR("ER0317", "Star record read failed");
        return result;
    }

    result.state = RecordState::Synced;
    result.direction = {.x = record.getX(), .y = record.getY(), .z = record.getZ()};
    result.distance = record.getDistance();

    return result;
}

file_string HeavenlyBodies::getName(uint8_t body) {
    file_string result;

    if (IS_STAR(body)) {
        openStarFile();
        result = getStarName(STAR_INDEX(body));
    }

    if (IS_SOLAR(body)) {
        openSolarFile();
        result = getSolarName(SOLAR_INDEX(body));
    }

    closeFile();

    return result;
}

file_string HeavenlyBodies::getStarName(uint8_t body) {
    star.reset();
    star.readAt(body);

    return star.getStarName();
}

file_string HeavenlyBodies::getSolarName(uint8_t body) {
    solar.reset();
    solar.readAt(body);

    return  solar.getName();
}

void HeavenlyBodies::openStarFile() {
    fileDescriptor = open(ASTRO_STAR_CATALOGUE, O_RDONLY);
    star.setFileDescriptor(fileDescriptor);
}

void HeavenlyBodies::openSolarFile() {
    fileDescriptor = open(ASTRO_SOLAR_SYSTEM_CATALOGUE, O_RDONLY);
    solar.setFileDescriptor(fileDescriptor);
}

void HeavenlyBodies::closeFile() {
    close(fileDescriptor);
    fileDescriptor = -1;
}


StarPositions starPositions = StarPositions();
HeavenlyBodies starNames = HeavenlyBodies();
