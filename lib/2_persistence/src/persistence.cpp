#include "persistence.h"
#include <geodesy.h>

PersistenceRecord Persistence = PersistenceRecord();

// Kept for the write mark, which save_persistence() brings up to date
static PersistenceHeader persistenceHeader = PersistenceHeader();

// A new record with the defaults, not yet saved. All zero is the rest: no positions, nothing set
static void set_defaults() {
    Persistence.reset();
    Persistence.setYear(0);
    Persistence.setHeightOfEye(0);
    Persistence.setShapeRatioThreshold(DEFAULT_SHAPE_RATIO_THRESHOLD);
    Persistence.setLogDestination(DEFAULT_LOG_DESTINATION);
}

void setup_persistence() {
    PersistenceHeader &header = persistenceHeader;

    LOG_STATUS("Persistence setup");

    // On the card, or in the flash without it, kept open for the device's life
    own_file_t file = open_own_file(PERSISTENCE_FILE, FILE_TYPE_PERSISTENCE, true);

    if (file.primary < 0) {
        LOG_ERROR("ER0123", "Failed to open persistence file for RW");
        // Kept in memory only, so that the values can still be used until a restart
        set_defaults();
        return;
    }

    header.setFileDescriptors(file);
    Persistence.setFileDescriptors(file);
    header.read();
    Persistence.readAt(0);

    // A file of another type, such as one from before the write mark, does not hold this record
    const bool headerRight = header.getState() == RecordState::Synced &&
                             header.getFileType() == FILE_TYPE_PERSISTENCE;

    // Started over, made again empty: a record of an older, longer layout would leave its end behind the new one
    const bool startOver = !headerRight || Persistence.getState() != RecordState::Synced;
    const bool restarted = !startOver || restart_own_file(file, PERSISTENCE_FILE, FILE_TYPE_PERSISTENCE);

    if (!restarted) {
        LOG_ERROR("ER0144", "Persistence file could not be started over; kept in memory only");
        set_defaults();
        return;
    }

    if (startOver) {
        header.setFileDescriptors(file);
        Persistence.setFileDescriptors(file);
        header.reset();
        header.setFileType();
        header.setVersion();
        header.saveHeader();

        set_defaults();
        Persistence.saveRecord();
    }

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0124", "Persistence header not OK");
    }
    if (Persistence.getState() != RecordState::Synced) {
        LOG_ERROR("ER0125", "Persistence record not OK");
    }
}

bool save_persistence() {
    // The write mark, at most once a boot: the header is saved only when it changes
    if (persistenceHeader.markWrite()) {
        persistenceHeader.saveHeader();
    }

    Persistence.saveRecord();

    if (Persistence.getState() != RecordState::Synced) {
        LOG_ERROR("ER0126", "Persistence record could not be saved, the change is lost on restart");
        return false;
    }

    return true;
}


// Record bodies


void PersistenceRecord::setCourse(const double course, const provenance_option provenance) {
    setScalar(COURSE, normalise_course(course), provenance);
}


scalar_p PersistenceRecord::getScalar(const size_t offset) const {
    scalar_p scalar;
    scalar.value = getDouble(offset);
    scalar.provenance = provenance_option(getByte(offset + SCALAR_PROVENANCE));

    return scalar;
}


void PersistenceRecord::setScalar(const size_t offset, const double value, const provenance_option provenance) {
    updateDouble(offset, value);
    updateByte(offset + SCALAR_PROVENANCE, provenance);
}
