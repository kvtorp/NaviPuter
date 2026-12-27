#include "persistence.h"
#include <geodesy.h>
#include <string.h>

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


own_variation_t PersistenceRecord::getOwnVariation() const {
    own_variation_t own;
    own.set = getByte(81) == 1;
    own.variation = getDouble(82);
    own.year = getDouble(90);
    own.annualChange = getDouble(98);
    own.latitude = getDouble(106);
    own.longitude = getDouble(114);
    own.radius = getDouble(122);

    return own;
}

void PersistenceRecord::setOwnVariation(const own_variation_t &own) {
    updateByte(81, own.set ? 1 : 0);
    updateDouble(82, own.variation);
    updateDouble(90, own.year);
    updateDouble(98, own.annualChange);
    updateDouble(106, own.latitude);
    updateDouble(114, own.longitude);
    updateDouble(122, own.radius);
}


// The home network's fields: the name, then the password, each a text with no terminator of its own when full
static constexpr size_t HOME_NAME = 146;
static constexpr size_t HOME_NAME_ROOM = 32;
static constexpr size_t HOME_PASSWORD = 178;
static constexpr size_t HOME_PASSWORD_ROOM = 64;

void PersistenceRecord::getHomeNetwork(char *name, const size_t nameSize, char *password,
                                       const size_t passwordSize) const {
    for (size_t n = 0; n + 1 < nameSize; n++) {
        name[n] = n < HOME_NAME_ROOM ? (char) getByte(HOME_NAME + n) : '\0';
    }

    for (size_t n = 0; n + 1 < passwordSize; n++) {
        password[n] = n < HOME_PASSWORD_ROOM - 1 ? (char) getByte(HOME_PASSWORD + n) : '\0';
    }

    name[nameSize > 0 ? nameSize - 1 : 0] = '\0';
    password[passwordSize > 0 ? passwordSize - 1 : 0] = '\0';
}

void PersistenceRecord::setHomeNetwork(const char *name, const char *password) {
    const size_t nameLength = strnlen(name, HOME_NAME_ROOM);
    const size_t passwordLength = strnlen(password, HOME_PASSWORD_ROOM - 1);

    for (size_t n = 0; n < HOME_NAME_ROOM; n++) {
        updateByte(HOME_NAME + n, n < nameLength ? (uint8_t) name[n] : 0);
    }

    for (size_t n = 0; n < HOME_PASSWORD_ROOM; n++) {
        updateByte(HOME_PASSWORD + n, n < passwordLength ? (uint8_t) password[n] : 0);
    }
}

void PersistenceRecord::setScalar(const size_t offset, const double value, const provenance_option provenance) {
    updateDouble(offset, value);
    updateByte(offset + SCALAR_PROVENANCE, provenance);
}
