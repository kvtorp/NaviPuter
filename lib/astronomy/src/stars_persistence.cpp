//
// Created by kvtor on 03/11/2026.
//
#include "stars_persistence.h"

Index BodyIndex = Index(INDEX_HEAVENLY_BODY);

SolarSystemEphemeris::SolarSystemEphemeris() : header(), record(header) {
}


void SolarSystemEphemeris::begin() {
    state = RecordState::Corrupt;

    // TODO: Here could go logic to choose the best file
    fileDescriptor = open(ASTRO_SOLAR_SYSTEM_EPHEMERIS, O_RDONLY);

    if (fileDescriptor < 0) {
        Serial.println("No planet positions");
        return;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);

    header.reset();
    record.reset();

    header.read();

    if (header.getState() != RecordState::Synced) {
        close(fileDescriptor);
        Serial.println("Planets positions header could not be read");
        return;
    }

    if (header.getFileType() != FILE_TYPE_SOLAR_EPHEMERIS) {
        close(fileDescriptor);
        Serial.println("Planet positions file is not a planet positions file");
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
        Serial.println("Date outside file range");
        Serial.println(timepoint.julianDay);
        Serial.println(startDay);
        Serial.println(numberOfDays);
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
        Serial.println("Record read failed");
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

    if (header.getFileType() != FILE_TYPE_STAR_POSITIONS) {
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





void ObservationList::begin() {
    state = RecordState::Corrupt;

    fileDescriptor = access(ASTRO_OBSERVATIONS, F_OK) == 0
                         ? open(ASTRO_OBSERVATIONS, O_RDWR) // known to exist
                         : open(ASTRO_OBSERVATIONS, O_RDWR | O_CREAT | O_EXCL);

    if (fileDescriptor < 0) {
        Serial.println("Could not open observations file");
        return;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);

    header.reset();
    record.reset();

    header.read();

    if (header.getState() == RecordState::Synced && header.getFileType() == FILE_TYPE_OBSERVATIONS) {
        state = RecordState::Synced;
        return;
    }

    // The list is temporary storage: a new, bad or foreign file is simply started over
    Serial.println("Observations file new or invalid, starting a new list");
    initialise();
}

void ObservationList::initialise() {
    // Resetting the count invalidates every line in the file; they are overwritten as observations are added
    header.reset();
    header.setFileType();
    header.setObservationCount(0);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        Serial.println("Observations header could not be written");
        state = RecordState::Corrupt;
        return;
    }

    state = RecordState::Synced;
}

void ObservationList::end() {
    close(fileDescriptor);
    fileDescriptor = -1;
    state = RecordState::Empty;
}

bool ObservationList::beginLazily() {
    const bool lazy = state == RecordState::Empty;

    if (lazy)
        begin();

    return lazy;
}

void ObservationList::endLazily(const bool lazy) {
    if (lazy)
        end();
}

uint32_t ObservationList::getObservationCount() {
    const bool lazy = beginLazily();
    const uint32_t result = wrapGetObservationCount();
    endLazily(lazy);

    return result;
}

bool ObservationList::getObservation(const uint32_t number, observation_t *observation) {
    const bool lazy = beginLazily();
    const bool result = wrapGetObservation(number, observation);
    endLazily(lazy);

    return result;
}

bool ObservationList::setObservation(const uint32_t number, const observation_t *observation) {
    const bool lazy = beginLazily();
    const bool result = wrapSetObservation(number, observation);
    endLazily(lazy);

    return result;
}

bool ObservationList::addObservation(const observation_t *observation, uint32_t *number) {
    const bool lazy = beginLazily();
    const bool result = wrapAddObservation(observation, number);
    endLazily(lazy);

    return result;
}

bool ObservationList::clear() {
    end();

    if (access(ASTRO_OBSERVATIONS, F_OK) != 0) {
        // Nothing to delete
        return true;
    }

    if (unlink(ASTRO_OBSERVATIONS) != 0) {
        Serial.println("Could not delete observations file");
        return false;
    }

    return true;
}

uint32_t ObservationList::wrapGetObservationCount() {
    if (state != RecordState::Synced) {
        Serial.println("Observation list not available");
        return 0;
    }

    return header.getObservationCount();
}

bool ObservationList::wrapGetObservation(const uint32_t number, observation_t *observation) {
    if (state != RecordState::Synced) {
        Serial.println("Observation list not available");
        return false;
    }

    if (number >= header.getObservationCount()) {
        Serial.println("Observation number out of range");
        return false;
    }

    record.reset();
    record.readAt(number);

    if (record.getState() != RecordState::Synced) {
        Serial.println("Observation read failed");
        return false;
    }

    return record.getObservation(observation);
}

bool ObservationList::wrapSetObservation(const uint32_t number, const observation_t *observation) {
    if (state != RecordState::Synced) {
        Serial.println("Observation list not available");
        return false;
    }

    if (number >= header.getObservationCount()) {
        Serial.println("Observation number out of range");
        return false;
    }

    record.reset();
    record.setObservationNumber(number);
    record.setObservation(observation);
    record.saveObservation();

    if (record.getState() != RecordState::Synced) {
        Serial.println("Observation write failed");
        return false;
    }

    return true;
}

bool ObservationList::wrapAddObservation(const observation_t *observation, uint32_t *number) {
    if (state != RecordState::Synced) {
        Serial.println("Observation list not available");
        return false;
    }

    const uint32_t next = header.getObservationCount();

    // Line first, then header: an interrupted add leaves an uncounted line, never a counted missing one
    record.reset();
    record.setObservationNumber(next);
    record.setObservation(observation);
    record.saveObservation();

    if (record.getState() != RecordState::Synced) {
        Serial.println("Observation line write failed");
        return false;
    }

    header.setObservationCount(next + 1);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        // The header buffer no longer matches the file
        Serial.println("Observations header write failed");
        state = RecordState::Corrupt;
        return false;
    }

    if (number != nullptr)
        *number = next;

    return true;
}


StarPositions starPositions = StarPositions();
HeavenlyBodies starNames = HeavenlyBodies();
ObservationList observationList = ObservationList();