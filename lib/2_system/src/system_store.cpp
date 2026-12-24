#include "system_store.h"
#include <fcntl.h>

// The live store's files: the card's, the primary, and the flash's
static const char *CARD_SYSTEM_FILE = "/sd/navi/system.bin";
static const char *CARD_HEALTH_FILE = "/sd/navi/health.bin";
static const char *FLASH_SYSTEM_FILE = "/flash/navi/system.bin";
static const char *FLASH_HEALTH_FILE = "/flash/navi/health.bin";
static const char *CARD_MEDIUM_FILE = "/sd/navi/medium.bin";
static const char *FLASH_MEDIUM_FILE = "/flash/navi/medium.bin";

// The count each medium's medium.bin was last read with or written with, or tried to be: written again only when the
// count is another, so that a medium that fails is not tried on every pass of the main loop. NOT_KEPT: not there or
// not sound, to be written
static constexpr uint32_t NOT_KEPT = UINT32_MAX;
static uint32_t mediumWritten[MEDIUM_COUNT] = { NOT_KEPT, NOT_KEPT, NOT_KEPT, NOT_KEPT };

static system_store_t live = {};
static uint32_t writes = 0;

// Kept off the stack
static StoreHeader storeHeader;
static DeviceRecord deviceRecord;
static DeviceRecord deviceOnFile;

/*
 * The device record of before the time log (2026-12-24), its marks those of the first five files alone: read when the
 * record is not, so that the boot count, the clock of the write marks, goes on. Written in the new layout at the next
 * save. To go once every device has saved its store again
 */
class EarlierDeviceRecord : public LineRecord<27, StoreHeader::bufferLength> {
public:
    void into(device_record_t *record) const {
        *record = device_record_t();
        record->boots = getInteger(0);
        record->bootsWithoutCard = getInteger(4);
        record->selfTestBoot = getInteger(8);
        record->selfTestPassed = getInteger(12);
        record->selfTestFailed = getInteger(16);

        for (uint8_t slot = 0; slot < 5; slot++) {
            record->ownMarks[slot] = getByte(20 + slot);
        }
    }

protected:
    uint32_t getIndex() const override { return 0; }
};

static EarlierDeviceRecord earlierRecord;
static HealthLine healthLine;
static HealthLine healthOnFile;
static MediumRecord mediumRecord;
static MediumRecord mediumOnFile;


// ************** Records

device_record_t DeviceRecord::get() const {
    device_record_t record;
    record.boots = getInteger(0);
    record.bootsWithoutCard = getInteger(4);
    record.selfTestBoot = getInteger(8);
    record.selfTestPassed = getInteger(12);
    record.selfTestFailed = getInteger(16);

    for (uint8_t slot = 0; slot < MULTI_COPY_COUNT; slot++) {
        record.ownMarks[slot] = getByte(20 + slot);
    }

    return record;
}

void DeviceRecord::set(const device_record_t &record) {
    reset();
    setField<uint32_t>(0, record.boots);
    setField<uint32_t>(4, record.bootsWithoutCard);
    setField<uint32_t>(8, record.selfTestBoot);
    setField<uint32_t>(12, record.selfTestPassed);
    setField<uint32_t>(16, record.selfTestFailed);

    for (uint8_t slot = 0; slot < MULTI_COPY_COUNT; slot++) {
        setField<uint8_t>(20 + slot, record.ownMarks[slot]);
    }
}

static constexpr uint8_t MARK_DAMAGED = 1;
static constexpr uint8_t MARK_OUT_OF_ORDER = 2;
static constexpr uint8_t MARK_HEADER_COPY = 4;    // Shifted left by the number of the header copy

copy_health_t HealthLine::get() const {
    copy_health_t health = {};
    health.firstReadsFailed = getInteger(3);
    health.readsAgainFailed = getInteger(7);
    health.recordsRepaired = getInteger(11);
    health.repairsFailed = getInteger(15);

    const uint8_t marks = getByte(19);
    health.damaged = (marks & MARK_DAMAGED) != 0;
    health.outOfOrder = (marks & MARK_OUT_OF_ORDER) != 0;

    for (uint8_t number = 0; number < MOST_HEADER_COPIES; number++) {
        health.headerCopyDamaged[number] = (marks & (MARK_HEADER_COPY << number)) != 0;
    }

    health.lastCheckBoot = getInteger(20);
    health.lastCheckSound = getByte(24) != 0;

    return health;
}

void HealthLine::set(const uint8_t slot, const uint8_t copy, const copy_health_t &health) {
    uint8_t marks = (health.damaged ? MARK_DAMAGED : 0) | (health.outOfOrder ? MARK_OUT_OF_ORDER : 0);

    for (uint8_t number = 0; number < MOST_HEADER_COPIES; number++) {
        marks |= health.headerCopyDamaged[number] ? MARK_HEADER_COPY << number : 0;
    }

    reset();
    setField<uint8_t>(0, DATA_FILES[slot].fileType);
    setField<uint8_t>(1, DATA_FILES[slot].number);
    setField<uint8_t>(2, copy);
    setField<uint32_t>(3, health.firstReadsFailed);
    setField<uint32_t>(7, health.readsAgainFailed);
    setField<uint32_t>(11, health.recordsRepaired);
    setField<uint32_t>(15, health.repairsFailed);
    setField<uint8_t>(19, marks);
    setField<uint32_t>(20, health.lastCheckBoot);
    setField<uint8_t>(24, health.lastCheckSound ? 1 : 0);
}


// ************** Reading

// Whether the file of fd holds the bytes from position on, so that reading them is not an error
static bool holds(const int fd, const size_t position, const size_t size) {
    const off_t length = lseek(fd, 0, SEEK_END);

    return length >= (off_t) (position + size);
}

static bool header_sound(const int fd, const uint8_t fileType) {
    const bool held = holds(fd, 0, StoreHeader::bufferLength);

    if (!held) {
        return false;
    }

    storeHeader.setFileDescriptor(fd);
    storeHeader.reset();
    storeHeader.read();

    return storeHeader.getState() == RecordState::Synced && storeHeader.getFileType() == fileType;
}

static bool wrap_read_system(const int fd, system_store_t *store) {
    if (!header_sound(fd, FILE_TYPE_SYSTEM)) {
        LOG_ERROR("ER1201", "System store: system.bin header not sound");
        return false;
    }

    store->device = storeHeader.getDevice();

    const bool held = holds(fd, StoreHeader::bufferLength, DeviceRecord::bufferLength);
    deviceRecord.setFileDescriptor(fd);
    deviceRecord.reset();

    if (held) {
        deviceRecord.readAt(0);
    }

    if (deviceRecord.getState() == RecordState::Synced) {
        store->record = deviceRecord.get();
        return true;
    }

    earlierRecord.setFileDescriptor(fd);
    earlierRecord.reset();

    if (holds(fd, StoreHeader::bufferLength, EarlierDeviceRecord::bufferLength)) {
        earlierRecord.readAt(0);
    }

    if (earlierRecord.getState() != RecordState::Synced) {
        LOG_ERROR("ER1202", "System store: the device record not sound");
        return false;
    }

    LOG_STATUS("System store: the device record of before the time log, read; saved anew at the next write");
    earlierRecord.into(&store->record);
    return true;
}

// The sound lines of this device's health.bin; the others stay at zero
static void wrap_read_health(const int fd, system_store_t *store) {
    if (!header_sound(fd, FILE_TYPE_COPY_HEALTH) || storeHeader.getDevice() != store->device) {
        LOG_ERROR("ER1203", "System store: health.bin header not sound, or of another device");
        return;
    }

    uint32_t unsound = 0;

    for (uint32_t index = 0; index < HEALTH_LINES; index++) {
        const bool held = holds(fd, StoreHeader::bufferLength + index * HealthLine::bufferLength,
                                HealthLine::bufferLength);
        healthLine.setFileDescriptor(fd);
        healthLine.reset();

        if (held) {
            healthLine.readAt(index);
        }

        const bool sound = healthLine.getState() == RecordState::Synced;
        unsound += sound ? 0 : 1;

        if (sound) {
            store->health[index / DATA_COPIES][index % DATA_COPIES] = healthLine.get();
        }
    }

    if (unsound > 0) {
        LOG_ERROR("ER1204", "System store: %lu lines of health.bin missing or not sound", (unsigned long) unsound);
    }
}

bool read_system_store(const char *systemPath, const char *healthPath, system_store_t *store) {
    *store = {};

    const int fd = open_file(systemPath, O_RDONLY);

    if (fd < 0) {
        return false;
    }

    const bool systemRead = wrap_read_system(fd, store);
    close(fd);

    if (!systemRead) {
        return false;
    }

    const int healthFd = open_file(healthPath, O_RDONLY);

    if (healthFd < 0) {
        LOG_STATUS("System store: no %s yet", healthPath);
        return true;
    }

    wrap_read_health(healthFd, store);
    close(healthFd);

    return true;
}


// ************** Writing

// A store file opened read-write, made if missing
static int open_store_file(const char *path) {
    const bool present = file_exists(path);

    return present ? open_file(path, O_RDWR) : open_file(path, O_RDWR | O_CREAT | O_EXCL, 0666);
}

// The header, unless the file holds it already. True if it is on the file
static bool write_header(const int fd, const uint8_t fileType, const uint64_t device) {
    const bool held = header_sound(fd, fileType) && storeHeader.getDevice() == device;

    if (held) {
        return true;
    }

    storeHeader.make(fileType, device);
    storeHeader.saveInto(fd);
    writes++;

    return storeHeader.getState() == RecordState::Synced;
}

// A line, unless the file holds it already, the same field for field. True if it is on the file
template<typename R>
static bool write_line(const int fd, const uint32_t index, R &line, R &onFile) {
    const bool held = holds(fd, StoreHeader::bufferLength + index * R::bufferLength, R::bufferLength);
    onFile.setFileDescriptor(fd);
    onFile.reset();

    if (held) {
        onFile.readAt(index);
    }

    const bool same = onFile.getState() == RecordState::Synced && onFile.sameFields(line);

    if (same) {
        return true;
    }

    line.saveInto(fd);
    writes++;

    return line.getState() == RecordState::Synced;
}

static bool wrap_write_system(const int fd, const system_store_t &store) {
    const bool headerWritten = write_header(fd, FILE_TYPE_SYSTEM, store.device);

    deviceRecord.set(store.record);
    const bool recordWritten = headerWritten && write_line(fd, 0, deviceRecord, deviceOnFile);

    return recordWritten;
}

static bool wrap_write_health(const int fd, const system_store_t &store) {
    bool written = write_header(fd, FILE_TYPE_COPY_HEALTH, store.device);

    for (uint32_t index = 0; index < HEALTH_LINES && written; index++) {
        const uint8_t slot = index / DATA_COPIES;
        const uint8_t copy = index % DATA_COPIES;

        healthLine.set(slot, copy, store.health[slot][copy]);
        written = write_line(fd, index, healthLine, healthOnFile);
    }

    return written;
}

bool write_system_store(const char *systemPath, const char *healthPath, const system_store_t &store) {
    const int fd = open_store_file(systemPath);

    if (fd < 0) {
        LOG_ERROR("ER1205", "System store: %s could not be opened to write", systemPath);
        return false;
    }

    const bool systemWritten = wrap_write_system(fd, store);
    close(fd);

    const int healthFd = open_store_file(healthPath);

    if (healthFd < 0) {
        LOG_ERROR("ER1206", "System store: %s could not be opened to write", healthPath);
        return false;
    }

    const bool healthWritten = wrap_write_health(healthFd, store);
    close(healthFd);

    if (!systemWritten || !healthWritten) {
        LOG_ERROR("ER1207", "System store: not all written to %s and %s", systemPath, healthPath);
        return false;
    }

    return true;
}

// ************** The media

bool read_medium_health(const char *path, uint32_t *misreads) {
    *misreads = 0;

    const int fd = open_file(path, O_RDONLY);

    if (fd < 0) {
        return false;
    }

    const bool headerSound = header_sound(fd, FILE_TYPE_MEDIUM_HEALTH);
    const bool held = headerSound && holds(fd, StoreHeader::bufferLength, MediumRecord::bufferLength);
    mediumRecord.setFileDescriptor(fd);
    mediumRecord.reset();

    if (held) {
        mediumRecord.readAt(0);
    }

    close(fd);

    if (mediumRecord.getState() != RecordState::Synced) {
        LOG_ERROR("ER1209", "Medium health: %s not sound; its misreads start again from 0", path);
        return false;
    }

    *misreads = mediumRecord.getMisreads();
    return true;
}

bool write_medium_health(const char *path, const uint32_t misreads) {
    const int fd = open_store_file(path);

    if (fd < 0) {
        LOG_ERROR("ER1210", "Medium health: %s could not be opened to write", path);
        return false;
    }

    const bool headerWritten = write_header(fd, FILE_TYPE_MEDIUM_HEALTH, 0);
    mediumRecord.reset();
    mediumRecord.setMisreads(misreads);
    const bool written = headerWritten && write_line(fd, 0, mediumRecord, mediumOnFile);
    close(fd);

    if (!written) {
        LOG_ERROR("ER1211", "Medium health: %s not written", path);
    }

    return written;
}

uint32_t system_store_writes() {
    return writes;
}


// ************** Merging

static uint32_t larger(const uint32_t a, const uint32_t b) {
    return a > b ? a : b;
}

static void merge_health(copy_health_t &into, const copy_health_t &from) {
    const bool fromLater = from.lastCheckBoot > into.lastCheckBoot;

    into.firstReadsFailed = larger(into.firstReadsFailed, from.firstReadsFailed);
    into.readsAgainFailed = larger(into.readsAgainFailed, from.readsAgainFailed);
    into.recordsRepaired = larger(into.recordsRepaired, from.recordsRepaired);
    into.repairsFailed = larger(into.repairsFailed, from.repairsFailed);
    into.damaged = into.damaged || from.damaged;
    into.outOfOrder = into.outOfOrder || from.outOfOrder;

    for (uint8_t number = 0; number < MOST_HEADER_COPIES; number++) {
        into.headerCopyDamaged[number] = into.headerCopyDamaged[number] || from.headerCopyDamaged[number];
    }

    into.lastCheckSound = fromLater ? from.lastCheckSound : into.lastCheckSound;
    into.lastCheckBoot = fromLater ? from.lastCheckBoot : into.lastCheckBoot;
}

void merge_system_store(system_store_t &into, const system_store_t &from) {
    const bool selfTestLater = from.record.selfTestBoot > into.record.selfTestBoot;

    into.record.boots = larger(into.record.boots, from.record.boots);
    into.record.bootsWithoutCard = larger(into.record.bootsWithoutCard, from.record.bootsWithoutCard);
    into.record.selfTestPassed = selfTestLater ? from.record.selfTestPassed : into.record.selfTestPassed;
    into.record.selfTestFailed = selfTestLater ? from.record.selfTestFailed : into.record.selfTestFailed;
    into.record.selfTestBoot = selfTestLater ? from.record.selfTestBoot : into.record.selfTestBoot;

    // Marked by either, as the masters' copies are
    for (uint8_t slot = 0; slot < MULTI_COPY_COUNT; slot++) {
        into.record.ownMarks[slot] |= from.record.ownMarks[slot];
    }

    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            merge_health(into.health[slot][copy], from.health[slot][copy]);
        }
    }
}


// ************** The live store

uint64_t device_id() {
    return ESP.getEfuseMac() & 0xFFFFFFFFFFFFULL;
}

// One medium's store, merged into the live one if it is this device's
static void merge_medium(const char *systemPath, const char *healthPath) {
    system_store_t store;
    const bool found = read_system_store(systemPath, healthPath, &store);

    if (!found) {
        LOG_STATUS("System store: none in %s", systemPath);
        return;
    }

    if (store.device != live.device) {
        LOG_ERROR("ER1208", "System store: %s is of another device, %012llx; left out", systemPath,
                  (unsigned long long) store.device);
        return;
    }

    merge_system_store(live, store);
}

void system_store_begin() {
    live = {};
    live.device = device_id();

    if (card_mounted()) {
        merge_medium(CARD_SYSTEM_FILE, CARD_HEALTH_FILE);
    }

    merge_medium(FLASH_SYSTEM_FILE, FLASH_HEALTH_FILE);

    live.record.boots++;
    live.record.bootsWithoutCard += card_mounted() ? 0 : 1;

    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            navigator_file_health(slot, copy) = live.health[slot][copy];
        }
    }

    for (uint8_t slot = 0; slot < MULTI_COPY_COUNT; slot++) {
        set_navigator_own_marks(slot, live.record.ownMarks[slot]);
    }

    // Each medium's own misreads, added to any counted before they were read
    uint32_t kept = 0;

    if (card_mounted()) {
        mediumWritten[MEDIUM_CARD] = read_medium_health(CARD_MEDIUM_FILE, &kept) ? kept : NOT_KEPT;
        set_medium_misreads(MEDIUM_CARD, kept + medium_misreads(MEDIUM_CARD));
    }

    mediumWritten[MEDIUM_FLASH] = read_medium_health(FLASH_MEDIUM_FILE, &kept) ? kept : NOT_KEPT;
    set_medium_misreads(MEDIUM_FLASH, kept + medium_misreads(MEDIUM_FLASH));

    set_write_mark({ live.device, live.record.boots });
    LOG_STATUS("Boot %lu of device %012llx, %lu of them without the card", (unsigned long) live.record.boots,
               (unsigned long long) live.device, (unsigned long) live.record.bootsWithoutCard);

    save_system_store();
}

void save_system_store() {
    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            live.health[slot][copy] = navigator_file_health(slot, copy);
        }
    }

    for (uint8_t slot = 0; slot < MULTI_COPY_COUNT; slot++) {
        live.record.ownMarks[slot] = navigator_own_marks(slot);
    }

    if (card_mounted()) {
        write_system_store(CARD_SYSTEM_FILE, CARD_HEALTH_FILE, live);
    }

    write_system_store(FLASH_SYSTEM_FILE, FLASH_HEALTH_FILE, live);
    save_medium_health();
}

// Whether two healths of a copy say the same, field by field
static bool same_health(const copy_health_t &a, const copy_health_t &b) {
    bool same = a.firstReadsFailed == b.firstReadsFailed && a.readsAgainFailed == b.readsAgainFailed &&
                a.recordsRepaired == b.recordsRepaired && a.repairsFailed == b.repairsFailed &&
                a.damaged == b.damaged && a.outOfOrder == b.outOfOrder && a.lastCheckBoot == b.lastCheckBoot &&
                a.lastCheckSound == b.lastCheckSound;

    for (uint8_t number = 0; number < MOST_HEADER_COPIES; number++) {
        same = same && a.headerCopyDamaged[number] == b.headerCopyDamaged[number];
    }

    return same;
}

void save_changed_health() {
    bool changed = false;

    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            changed = changed || !same_health(live.health[slot][copy], navigator_file_health(slot, copy));
        }
    }

    for (uint8_t slot = 0; slot < MULTI_COPY_COUNT; slot++) {
        changed = changed || live.record.ownMarks[slot] != navigator_own_marks(slot);
    }

    if (!changed) {
        return;
    }

    LOG_STATUS("The health of the files changed: the system store saved");
    save_system_store();
}

// A medium.bin written only when its count is another than last written, or tried
static void save_medium(const medium_t medium, const char *path) {
    const uint32_t misreads = medium_misreads(medium);

    if (misreads == mediumWritten[medium]) {
        return;
    }

    write_medium_health(path, misreads);
    mediumWritten[medium] = misreads;
}

void save_medium_health() {
    if (card_mounted()) {
        save_medium(MEDIUM_CARD, CARD_MEDIUM_FILE);
    }

    save_medium(MEDIUM_FLASH, FLASH_MEDIUM_FILE);
}

void record_self_test(const uint32_t passed, const uint32_t failed) {
    live.record.selfTestBoot = live.record.boots;
    live.record.selfTestPassed = passed;
    live.record.selfTestFailed = failed;

    save_system_store();
}

uint32_t boot_number() {
    return live.record.boots;
}

const device_record_t &device_record() {
    return live.record;
}
