#include "observation_files.h"

// Record bodies

bool ObservationRecord::getObservation(observation_t *observation) const {
    if (state == RecordState::Empty || state == RecordState::Corrupt) {
        LOG_ERROR("ER0304", "Wrong state for getObservation");
        return false;
    }

    memcpy(observation, buffer + OBSERVATION_OFFSET, sizeof(observation_t));
    return true;
}


void ObservationRecord::setObservation(const observation_t *observation) {
    memcpy(buffer + OBSERVATION_OFFSET, observation, sizeof(observation_t));
    state = ( state == RecordState::Empty || state == RecordState::New ) ? RecordState::New : RecordState::Updated;
}


// Files

void ObservationList::begin() {
    state = RecordState::Corrupt;

    fileDescriptor = access(working_path(ASTRO_OBSERVATIONS), F_OK) == 0
                         ? open(working_path(ASTRO_OBSERVATIONS), O_RDWR) // known to exist
                         : open(working_path(ASTRO_OBSERVATIONS), O_RDWR | O_CREAT | O_EXCL);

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

    if (access(working_path(ASTRO_OBSERVATIONS), F_OK) != 0) {
        // Nothing to delete
        return true;
    }

    const int unlinkedObservationsFile = unlink(working_path(ASTRO_OBSERVATIONS));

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

    // The write mark, at most once a boot: the header is saved only when it changes
    if (header.markWrite()) {
        header.saveHeader();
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


ObservationList observationList = ObservationList();


bool InterceptList::create() {
    const bool cleared = clear();

    if (!cleared) {
        LOG_ERROR("ER0331", "Old intercepts file could not be deleted");
        return false;
    }

    state = RecordState::Corrupt;

    fileDescriptor = open(working_path(ASTRO_INTERCEPTS), O_RDWR | O_CREAT | O_EXCL);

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

    if (access(working_path(ASTRO_INTERCEPTS), F_OK) != 0) {
        LOG_ERROR("ER0338", "No intercepts file");
        return false;
    }

    fileDescriptor = open(working_path(ASTRO_INTERCEPTS), O_RDWR);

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

    // The write mark, at most once a boot: the header is saved only when it changes
    if (header.markWrite()) {
        header.saveHeader();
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

    if (access(working_path(ASTRO_INTERCEPTS), F_OK) != 0) {
        // Nothing to delete
        return true;
    }

    const int unlinkedInterceptsFile = unlink(working_path(ASTRO_INTERCEPTS));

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

    fileDescriptor = open(working_path(ASTRO_FIXES), O_RDWR | O_CREAT | O_EXCL);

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

    if (access(working_path(ASTRO_FIXES), F_OK) != 0) {
        // Nothing to delete
        return true;
    }

    const int unlinkedFixesFile = unlink(working_path(ASTRO_FIXES));

    if (unlinkedFixesFile != 0) {
        LOG_ERROR("ER0355", "Could not delete fixes file");
        return false;
    }

    return true;
}

FixList fixList = FixList();
