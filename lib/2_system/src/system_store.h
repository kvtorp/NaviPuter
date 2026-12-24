//
// The system store (info/file-hardening.md): what the device learns about itself, kept across restarts. What the
// navigator chooses stays in the persistence record. Two files, one for each entity:
// - system.bin, the device: its boots, the boots without the card, the last self test, and the copies of its own
//   files marked to be rebuilt;
// - health.bin, one line for each copy of each data file: what was found of it (copy_health in records.h).
// And on each medium, medium.bin: the medium's own misreads, of no device, never merged, so that the card's follow it.
// Both are kept on the card and in the flash. The counts only grow, so two copies that differ are merged by taking the
// larger of each; the marks are merged by either. The boot number is the device's clock for all of it: the time of
// day is set by hand. Each file carries the device it belongs to: a card from another device is not merged.
//

#ifndef NAVIPUTER_SYSTEM_STORE_H
#define NAVIPUTER_SYSTEM_STORE_H
#include <records.h>

/***
 * Header of both files:
 * File type 1 byte
 * Device 6 bytes, the chip's MAC address: the high 16 bits, then the low 32
 * Checksum 2 bytes
 */
class StoreHeader : public HeaderRecord<9> {
public:
    uint8_t getFileType() const {
        return getByte(0);
    }

    uint64_t getDevice() const {
        return ((uint64_t) getShort(1) << 32) | getInteger(3);
    }

    void make(const uint8_t fileType, const uint64_t device) {
        reset();
        setField<uint8_t>(0, fileType);
        setField<uint16_t>(1, (uint16_t) (device >> 32));
        setField<uint32_t>(3, (uint32_t) device);
    }
};

// The device's own record, the one line of system.bin
typedef struct device_record_t {
    uint32_t boots;             // Counted at every startup: the boot number
    uint32_t bootsWithoutCard;  // Of them, in flash-only mode
    uint32_t selfTestBoot;      // The boot of the last self test, 0 if none
    uint32_t selfTestPassed;
    uint32_t selfTestFailed;
    uint8_t ownMarks[MULTI_COPY_COUNT];     // The rebuild marks of the own files kept in copies, one bit a copy
} device_record_t;

/***
 * The device record:
 * Boots, boots without the card, self test boot, passed, failed: 4 bytes each
 * The rebuild marks of the own files kept in copies, by MULTI_COPY_TYPES: 1 byte each, one bit a copy (records.h),
 *   MOST_MULTI_COPY_TYPES bytes, those past the files zero
 * Checksum 2 bytes
 */
class DeviceRecord : public LineRecord<22 + MOST_MULTI_COPY_TYPES, StoreHeader::bufferLength> {
public:
    device_record_t get() const;
    void set(const device_record_t &record);

protected:
    uint32_t getIndex() const override { return 0; }
};

/***
 * A health line, one for each copy of each data file:
 * File type 1 byte, number 1 byte, copy 1 byte: its place, by the file in DATA_FILES, its type and its number among
 *   the files of the type, and the copy (law 3)
 * First reads failed, reads again failed, records repaired, repairs failed: 4 bytes each
 * Marks 1 byte: damaged, out of order, then the header copies damaged, one bit each
 * Last check: its boot 4 bytes, sound 1 byte
 * Checksum 2 bytes
 */
class HealthLine : public LineRecord<27, StoreHeader::bufferLength> {
public:
    uint8_t getFileType() const {
        return getByte(0);
    }

    uint8_t getNumber() const {
        return getByte(1);
    }

    uint8_t getCopy() const {
        return getByte(2);
    }

    copy_health_t get() const;
    // The line of the copy of the data file at slot of DATA_FILES
    void set(uint8_t slot, uint8_t copy, const copy_health_t &health);

protected:
    uint32_t getIndex() const override {
        return (uint32_t) data_file_slot(getFileType(), getNumber()) * DATA_COPIES + getCopy();
    }

    bool isAt(const uint32_t index) const override {
        return getIndex() == index && getCopy() < DATA_COPIES &&
               data_file_slot(getFileType(), getNumber()) < DATA_FILE_COUNT;
    }
};

constexpr uint32_t HEALTH_LINES = (uint32_t) DATA_FILE_COUNT * DATA_COPIES;

/***
 * medium.bin, on each medium: what the medium knows of itself (medium_t in records.h). The header of the store, of no
 * device (0), as the card's goes with the card into another device; one line:
 * Misreads 4 bytes
 * Checksum 2 bytes
 */
class MediumRecord : public LineRecord<6, StoreHeader::bufferLength> {
public:
    uint32_t getMisreads() const {
        return getInteger(0);
    }

    void setMisreads(const uint32_t misreads) {
        setField<uint32_t>(0, misreads);
    }

protected:
    uint32_t getIndex() const override { return 0; }
};

// The misreads kept in a medium.bin; false, and 0, if it is missing or not sound
bool read_medium_health(const char *path, uint32_t *misreads);

// The misreads into a medium.bin, made if missing; not written if it holds them already
bool write_medium_health(const char *path, uint32_t misreads);

// The whole store, as read from one medium or as kept
typedef struct system_store_t {
    uint64_t device;
    device_record_t record;
    copy_health_t health[DATA_FILE_COUNT][DATA_COPIES];
} system_store_t;

/*
 * Reads a store from its two files into store, zeroed first. A line that is not sound is left at zero: the other
 * medium, or a later count, fills it. False if system.bin is missing or its header or record is not sound
 */
bool read_system_store(const char *systemPath, const char *healthPath, system_store_t *store);

/*
 * Writes a store into its two files, made if missing. Frugal: a header or line already on the file as it is is not
 * written again. False if a file could not be opened, or a write failed
 */
bool write_system_store(const char *systemPath, const char *healthPath, const system_store_t &store);

// The larger of each count, either of each mark; the later last check and last self test
void merge_system_store(system_store_t &into, const system_store_t &from);

// Lines and headers written by write_system_store since the device started: for the self test of its frugality
uint32_t system_store_writes();


/*
 * The live store. At startup, after the card and the flash are mounted (set_card_mounted): reads both copies of this
 * device's store, merges them, counts this boot, sets the write mark, and saves. A store of another device is left
 * out, and overwritten at the next save
 */
void system_store_begin();

// Saves the live store, with what copy_health holds of the navigator's copies, to the card, if mounted, and the flash;
// and each medium's misreads to its own medium.bin
void save_system_store();

// Each medium's misreads to its medium.bin, if they grew since last saved: cheap, for the main loop to call
void save_medium_health();

// The system store saved when what is known of the copies' health, or of the own files' copies, is other than last
// saved: a mark made by a read survives a restart, so that the way in can tell of it (the user, 2026-12-18). Nothing
// is written otherwise
void save_changed_health();

// Keeps the outcome of a self test, and saves
void record_self_test(uint32_t passed, uint32_t failed);

// The boot number: 0 until system_store_begin()
uint32_t boot_number();

// The chip's MAC address, 48 bits
uint64_t device_id();

const device_record_t &device_record();

#endif //NAVIPUTER_SYSTEM_STORE_H
