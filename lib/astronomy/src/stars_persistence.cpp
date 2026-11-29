//
// Created by kvtor on 03/11/2026.
//
#include "stars_persistence.h"

BodyIndexFile BodyIndex = BodyIndexFile(INDEX_HEAVENLY_BODY);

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





void ObservationList::begin() {
    state = RecordState::Corrupt;

    fileDescriptor = access(ASTRO_OBSERVATIONS, F_OK) == 0
                         ? open(ASTRO_OBSERVATIONS, O_RDWR) // known to exist
                         : open(ASTRO_OBSERVATIONS, O_RDWR | O_CREAT | O_EXCL);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0318", "Could not open observations file");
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
    LOG_STATUS("Observations file new or invalid, starting a new list");
    initialise();
}

void ObservationList::initialise() {
    // Resetting the count invalidates every line in the file; they are overwritten as observations are added
    header.reset();
    header.setFileType();
    header.setObservationCount(0);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0319", "Observations header could not be written");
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

bool ObservationList::deleteObservation(const uint32_t number) {
    const bool lazy = beginLazily();
    const bool result = wrapDeleteObservation(number);
    endLazily(lazy);

    return result;
}

bool ObservationList::clear() {
    end();

    if (access(ASTRO_OBSERVATIONS, F_OK) != 0) {
        // Nothing to delete
        return true;
    }

    const int unlinkedObservationsFile = unlink(ASTRO_OBSERVATIONS);

    if (unlinkedObservationsFile != 0) {
        LOG_ERROR("ER0320", "Could not delete observations file");
        return false;
    }

    return true;
}

uint32_t ObservationList::wrapGetObservationCount() {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0321", "Observation list not available for count");
        return 0;
    }

    return header.getObservationCount();
}

bool ObservationList::wrapGetObservation(const uint32_t number, observation_t *observation) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0322", "Observation list not available for get");
        return false;
    }

    if (number >= header.getObservationCount()) {
        LOG_ERROR("ER0323", "Observation number out of range for get");
        return false;
    }

    record.reset();
    record.readAt(number);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0324", "Observation read failed");
        return false;
    }

    return record.getObservation(observation);
}

bool ObservationList::wrapSetObservation(const uint32_t number, const observation_t *observation) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0325", "Observation list not available for set");
        return false;
    }

    if (number >= header.getObservationCount()) {
        LOG_ERROR("ER0326", "Observation number out of range for set");
        return false;
    }

    record.reset();
    record.setObservationNumber(number);
    record.setObservation(observation);
    record.saveObservation();

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0327", "Observation write failed");
        return false;
    }

    return true;
}

bool ObservationList::wrapAddObservation(const observation_t *observation, uint32_t *number) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0328", "Observation list not available for add");
        return false;
    }

    const uint32_t next = header.getObservationCount();

    // Line first, then header: an interrupted add leaves an uncounted line, never a counted missing one
    record.reset();
    record.setObservationNumber(next);
    record.setObservation(observation);
    record.saveObservation();

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0329", "Observation line write failed");
        return false;
    }

    header.setObservationCount(next + 1);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        // The header buffer no longer matches the file
        LOG_ERROR("ER0330", "Observations header write failed");
        state = RecordState::Corrupt;
        return false;
    }

    if (number != nullptr)
        *number = next;

    return true;
}

bool ObservationList::wrapDeleteObservation(const uint32_t number) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0371", "Observation list not available for delete");
        return false;
    }

    const uint32_t count = header.getObservationCount();

    if (number >= count) {
        LOG_ERROR("ER0372", "Observation number out of range for delete");
        return false;
    }

    // Lines first, then header: an interrupted delete leaves one observation twice, never one missing
    for (uint32_t next = number + 1; next < count; next++) {
        record.reset();
        record.readAt(next);

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER0373", "Observation %lu could not be read for moving up", (unsigned long) next);
            return false;
        }

        record.setObservationNumber(next - 1);
        record.saveObservation();

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER0374", "Observation %lu could not be moved up", (unsigned long) next);
            return false;
        }
    }

    header.setObservationCount(count - 1);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        // The header buffer no longer matches the file
        LOG_ERROR("ER0375", "Observations header write failed");
        state = RecordState::Corrupt;
        return false;
    }

    return true;
}


StarPositions starPositions = StarPositions();
HeavenlyBodies starNames = HeavenlyBodies();
ObservationList observationList = ObservationList();


bool InterceptList::create() {
    const bool cleared = clear();

    if (!cleared) {
        LOG_ERROR("ER0331", "Old intercepts file could not be deleted");
        return false;
    }

    state = RecordState::Corrupt;

    fileDescriptor = open(ASTRO_INTERCEPTS, O_RDWR | O_CREAT | O_EXCL);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0332", "Could not create intercepts file");
        return false;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);

    header.reset();
    record.reset();

    header.setFileType();
    header.setInterceptCount(0);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0333", "Intercepts header could not be written");
        end();
        return false;
    }

    state = RecordState::Synced;
    return true;
}

bool InterceptList::begin() {
    state = RecordState::Corrupt;

    if (access(ASTRO_INTERCEPTS, F_OK) != 0) {
        LOG_ERROR("ER0338", "No intercepts file");
        return false;
    }

    fileDescriptor = open(ASTRO_INTERCEPTS, O_RDWR);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0339", "Could not open intercepts file");
        return false;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);

    header.reset();
    record.reset();

    header.read();

    if (header.getState() != RecordState::Synced || header.getFileType() != FILE_TYPE_INTERCEPTS) {
        LOG_ERROR("ER0340", "Intercepts header invalid");
        end();
        return false;
    }

    state = RecordState::Synced;
    return true;
}

uint32_t InterceptList::getInterceptCount() {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0341", "Intercept list not available for count");
        return 0;
    }

    return header.getInterceptCount();
}

bool InterceptList::getIntercept(const uint32_t number, Vector3D *intercept) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0342", "Intercept list not available for get");
        return false;
    }

    if (number >= header.getInterceptCount()) {
        LOG_ERROR("ER0343", "Intercept number out of range for get");
        return false;
    }

    record.reset();
    record.readAt(number);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0344", "Intercept read failed");
        return false;
    }

    *intercept = record.getIntercept();
    return true;
}

bool InterceptList::getUsage(const uint32_t number, uint32_t *leftObservation, uint32_t *rightObservation,
                             bool *inUse) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0356", "Intercept list not available for usage");
        return false;
    }

    if (number >= header.getInterceptCount()) {
        LOG_ERROR("ER0357", "Intercept number out of range for usage");
        return false;
    }

    record.reset();
    record.readAt(number);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0358", "Intercept read failed for usage");
        return false;
    }

    *leftObservation = record.getLeftObservation();
    *rightObservation = record.getRightObservation();
    *inUse = record.getInUse();
    return true;
}

bool InterceptList::setInUse(const uint32_t number, const bool inUse) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0345", "Intercept list not available for in-use update");
        return false;
    }

    if (number >= header.getInterceptCount()) {
        LOG_ERROR("ER0346", "Intercept number out of range for in-use update");
        return false;
    }

    record.reset();
    record.readAt(number);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0347", "Intercept read failed for in-use update");
        return false;
    }

    record.setInUse(inUse);
    record.saveIntercept();

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0348", "Intercept in-use write failed");
        return false;
    }

    return true;
}

void InterceptList::end() {
    close(fileDescriptor);
    fileDescriptor = -1;
    state = RecordState::Empty;
}

bool InterceptList::addIntercept(const uint32_t leftObservation, const uint32_t rightObservation,
                                 const Vector3D &intercept, const bool inUse, uint32_t *number) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0334", "Intercept list not available for add");
        return false;
    }

    const uint32_t next = header.getInterceptCount();

    // Line first, then header: an interrupted add leaves an uncounted line, never a counted missing one
    record.reset();
    record.setInterceptIndex(next);
    record.setObservations(leftObservation, rightObservation);
    record.setInUse(inUse);
    record.setIntercept(intercept);
    record.saveIntercept();

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0335", "Intercept line write failed");
        return false;
    }

    header.setInterceptCount(next + 1);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        // The header buffer no longer matches the file
        LOG_ERROR("ER0336", "Intercepts header write failed");
        state = RecordState::Corrupt;
        return false;
    }

    *number = next;
    return true;
}

bool InterceptList::clear() {
    end();

    if (access(ASTRO_INTERCEPTS, F_OK) != 0) {
        // Nothing to delete
        return true;
    }

    const int unlinkedInterceptsFile = unlink(ASTRO_INTERCEPTS);

    if (unlinkedInterceptsFile != 0) {
        LOG_ERROR("ER0337", "Could not delete intercepts file");
        return false;
    }

    return true;
}

InterceptList interceptList = InterceptList();


bool FixList::create() {
    const bool cleared = clear();

    if (!cleared) {
        LOG_ERROR("ER0349", "Old fixes file could not be deleted");
        return false;
    }

    state = RecordState::Corrupt;

    fileDescriptor = open(ASTRO_FIXES, O_RDWR | O_CREAT | O_EXCL);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0350", "Could not create fixes file");
        return false;
    }

    header.setFileDescriptor(fileDescriptor);
    record.setFileDescriptor(fileDescriptor);

    header.reset();
    record.reset();

    header.setFileType();
    header.setFixCount(0);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0351", "Fixes header could not be written");
        end();
        return false;
    }

    state = RecordState::Synced;
    return true;
}

void FixList::end() {
    close(fileDescriptor);
    fileDescriptor = -1;
    state = RecordState::Empty;
}

bool FixList::addFix(const uint32_t inlierCount, const Vector3D &location, uint32_t *number) {
    if (state != RecordState::Synced) {
        LOG_ERROR("ER0352", "Fix list not available for add");
        return false;
    }

    const uint32_t next = header.getFixCount();

    // Line first, then header: an interrupted add leaves an uncounted line, never a counted missing one
    record.reset();
    record.setFixIndex(next);
    record.setInlierCount(inlierCount);
    record.setLocation(location);
    record.saveFix();

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER0353", "Fix line write failed");
        return false;
    }

    header.setFixCount(next + 1);
    header.saveHeader();

    if (header.getState() != RecordState::Synced) {
        // The header buffer no longer matches the file
        LOG_ERROR("ER0354", "Fixes header write failed");
        state = RecordState::Corrupt;
        return false;
    }

    *number = next;
    return true;
}

bool FixList::clear() {
    end();

    if (access(ASTRO_FIXES, F_OK) != 0) {
        // Nothing to delete
        return true;
    }

    const int unlinkedFixesFile = unlink(ASTRO_FIXES);

    if (unlinkedFixesFile != 0) {
        LOG_ERROR("ER0355", "Could not delete fixes file");
        return false;
    }

    return true;
}

FixList fixList = FixList();


bool ResultLog::begin() {
    const bool resultsOpened = results.open();

    if (!resultsOpened) {
        return false;
    }

    const bool observationsOpened = observations.open();

    if (!observationsOpened) {
        results.close();
        return false;
    }

    const bool interceptsOpened = intercepts.open();

    if (!interceptsOpened) {
        results.close();
        observations.close();
        return false;
    }

    return true;
}

void ResultLog::end() {
    results.close();
    observations.close();
    intercepts.close();
}

bool ResultLog::commit() {
    const bool observationsCommitted = observations.commit();

    if (!observationsCommitted) {
        return false;
    }

    const bool interceptsCommitted = intercepts.commit();

    if (!interceptsCommitted) {
        return false;
    }

    return results.commit();
}

ResultLog resultLog = ResultLog();


// ************** BodyIndexFile

void BodyIndexFile::initialise() {
    Index::initialise();

    if (getState() != RecordState::Synced) {
        LOG_STATUS("Body index could not be opened, rebuilding");
        rebuild();
        return;
    }

    if (getVertexCount() < BODY_INDEX_MINIMUM_VERTICES) {
        LOG_STATUS("Body index has %lu vertices, a complete index at least %lu, rebuilding",
                   (unsigned long) getVertexCount(), (unsigned long) BODY_INDEX_MINIMUM_VERTICES);
        rebuild();
        return;
    }
}

void BodyIndexFile::rebuild() {
    const unsigned long start = micros();

    /*
     * Builds on what Index::initialise() left: an index that did not load cleanly was replaced by an empty one there,
     * and an incomplete but sound index is completed, as adding a name that is already present changes nothing.
     */
    openFile(true);

    if (getState() != RecordState::Synced) {
        LOG_ERROR("ER0361", "Body index could not be opened for writing");
        return;
    }

    wrapRebuild();
    closeFile();

    LOG_STATUS("Body index rebuilt in %lu us", micros() - start);
}

void BodyIndexFile::wrapRebuild() {
    // Each catalogue is added on its own; a failing one does not stop the other
    const bool starsAdded = addStars();
    const bool solarBodiesAdded = addSolarBodies();

    if (!starsAdded || !solarBodiesAdded) {
        LOG_ERROR("ER0362", "Body index is incomplete: stars %s, solar system %s",
                  starsAdded ? "added" : "missing", solarBodiesAdded ? "added" : "missing");
        return;
    }
}

bool BodyIndexFile::addStars() {
    const int fileDescriptor = open(ASTRO_STAR_CATALOGUE, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0363", "No star catalogue");
        return false;
    }

    const bool result = wrapAddStars(fileDescriptor);
    close(fileDescriptor);

    return result;
}

bool BodyIndexFile::wrapAddStars(const int fileDescriptor) {
    StarCatalogueHeader catalogueHeader = StarCatalogueHeader();
    StarCatalogueRecord catalogueRecord = StarCatalogueRecord();

    catalogueHeader.setFileDescriptor(fileDescriptor);
    catalogueRecord.setFileDescriptor(fileDescriptor);

    catalogueHeader.read();

    if (catalogueHeader.getState() != RecordState::Synced) {
        LOG_ERROR("ER0364", "Star catalogue header could not be read");
        return false;
    }

    if (catalogueHeader.getFileType() != FILE_TYPE_STAR_CATALOGUE) {
        LOG_ERROR("ER0365", "Star catalogue file is not a star catalogue");
        return false;
    }

    const int numberOfStars = catalogueHeader.getNumStars();

    for (int i = 0; i < numberOfStars; i++) {
        catalogueRecord.reset();
        catalogueRecord.readNext();

        if (catalogueRecord.getState() != RecordState::Synced) {
            // One unreadable star is left out; the rest are still worth having
            LOG_ERROR("ER0366", "Star catalogue record %d could not be read", i);
            continue;
        }

        add(catalogueRecord.getStarName(), STAR(catalogueRecord.getStarIndex()));
    }

    return true;
}

bool BodyIndexFile::addSolarBodies() {
    const int fileDescriptor = open(ASTRO_SOLAR_SYSTEM_CATALOGUE, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0367", "No solar system catalogue");
        return false;
    }

    const bool result = wrapAddSolarBodies(fileDescriptor);
    close(fileDescriptor);

    return result;
}

bool BodyIndexFile::wrapAddSolarBodies(const int fileDescriptor) {
    SolarCatalogHeader solarHeader = SolarCatalogHeader();
    SolarCatalogBody solarBody = SolarCatalogBody();

    solarHeader.setFileDescriptor(fileDescriptor);
    solarBody.setFileDescriptor(fileDescriptor);

    solarHeader.read();

    if (solarHeader.getState() != RecordState::Synced) {
        LOG_ERROR("ER0368", "Solar catalogue header could not be read");
        return false;
    }

    if (solarHeader.getFileType() != FILE_TYPE_SOLAR_CATALOGUE) {
        LOG_ERROR("ER0369", "Solar catalogue file is not a solar catalogue");
        return false;
    }

    const int numberOfBodies = solarHeader.getNumObjects();

    for (int i = 0; i < numberOfBodies; i++) {
        solarBody.reset();
        solarBody.readNext();

        if (solarBody.getState() != RecordState::Synced) {
            LOG_ERROR("ER0370", "Solar catalogue record %d could not be read", i);
            continue;
        }

        // Bodies not in use are left out of the index
        if (solarBody.getUsed() == 0) {
            continue;
        }

        add(solarBody.getName(), SOLAR(solarBody.getBodyIndex()));
    }

    return true;
}
