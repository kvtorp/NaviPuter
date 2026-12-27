#include "persistence.h"
#include <geodesy.h>
#include <string.h>
#include <esp_mac.h>
#include <esp_efuse.h>
#include <esp_efuse_table.h>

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
        return;
    }

    // A card borrowed from another device: written last by it, its write mark says so
    const uint64_t writer = header.getWriteMark().device;
    const bool borrowed = !startOver && writer != 0 && writer != current_write_mark().device;

    if (Persistence.adoptHomeNetwork(borrowed)) {
        save_persistence();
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


// The home network's fields: the name, then the password, each a text with no terminator of its own when full; the
// password scrambled for this device, marked so
static constexpr size_t HOME_SCRAMBLED = 130;
static constexpr size_t HOME_NAME = 146;
static constexpr size_t HOME_NAME_ROOM = 32;
static constexpr size_t HOME_PASSWORD = 178;
static constexpr size_t HOME_PASSWORD_ROOM = 64;
static constexpr uint8_t HOME_IS_SCRAMBLED = 1;

/*
 * The home password's key (the user, 2026-12-27: scrambled with the device's MAC): the chip's unique id, in eFuse and
 * written nowhere else, folded with its MAC, which the write mark already puts in every header and so would not hide
 * it alone. A card in a reader shows the password scrambled; another device cannot read it either. Read once
 */
static const uint8_t *home_key() {
    static uint8_t key[16] = {};
    static bool made = false;

    if (made) {
        return key;
    }

    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    esp_efuse_read_field_blob(ESP_EFUSE_OPTIONAL_UNIQUE_ID, key, 8 * sizeof(key));

    for (size_t n = 0; n < sizeof(key); n++) {
        key[n] ^= mac[n % sizeof(mac)];
    }

    made = true;
    return key;
}

// The key's byte for a place of the password, so that the same letter scrambles differently along it
static uint8_t home_key_byte(const size_t n) {
    return home_key()[n % 16] ^ (uint8_t) (n * 151 + 89);
}

void PersistenceRecord::getHomeNetwork(char *name, const size_t nameSize, char *password,
                                       const size_t passwordSize) const {
    const bool scrambled = getByte(HOME_SCRAMBLED) == HOME_IS_SCRAMBLED;

    for (size_t n = 0; n + 1 < nameSize; n++) {
        name[n] = n < HOME_NAME_ROOM ? (char) getByte(HOME_NAME + n) : '\0';
    }

    for (size_t n = 0; n + 1 < passwordSize; n++) {
        const uint8_t key = scrambled ? home_key_byte(n) : 0;
        password[n] = n < HOME_PASSWORD_ROOM - 1 ? (char) (getByte(HOME_PASSWORD + n) ^ key) : '\0';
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

    // The room after the password scrambled too, so that its length does not show
    for (size_t n = 0; n < HOME_PASSWORD_ROOM; n++) {
        updateByte(HOME_PASSWORD + n, (n < passwordLength ? (uint8_t) password[n] : 0) ^ home_key_byte(n));
    }

    updateByte(HOME_SCRAMBLED, HOME_IS_SCRAMBLED);
}

bool PersistenceRecord::adoptHomeNetwork(const bool borrowed) {
    char name[HOME_NAME_ROOM + 1];
    char password[HOME_PASSWORD_ROOM];
    getHomeNetwork(name, sizeof(name), password, sizeof(password));
    const bool plain = getByte(HOME_SCRAMBLED) != HOME_IS_SCRAMBLED;

    if (!borrowed && !plain) {
        return false;
    }

    // Another device's password cannot be read here: the name is kept, the password typed again in the web view
    setHomeNetwork(name, borrowed ? "" : password);
    LOG_STATUS("Persistence: the home network's password %s", borrowed ? "of another device's settings cleared"
                                                                         : "scrambled for this device");
    return true;
}

void PersistenceRecord::getHomePasswordAsKept(uint8_t *kept, const size_t size) const {
    for (size_t n = 0; n < size; n++) {
        kept[n] = n < HOME_PASSWORD_ROOM ? getByte(HOME_PASSWORD + n) : 0;
    }
}

void PersistenceRecord::setScalar(const size_t offset, const double value, const provenance_option provenance) {
    updateDouble(offset, value);
    updateByte(offset + SCALAR_PROVENANCE, provenance);
}
