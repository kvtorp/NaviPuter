#include "system_store_test.h"
#include "system_store.h"
#include <self_test.h>
#include <fcntl.h>

static const char *TEST_SYSTEM_A = "/sd/navi/test/system-a.bin";
static const char *TEST_HEALTH_A = "/sd/navi/test/health-a.bin";
static const char *TEST_SYSTEM_B = "/sd/navi/test/system-b.bin";
static const char *TEST_HEALTH_B = "/sd/navi/test/health-b.bin";
static const char *TEST_MEDIUM = "/sd/navi/test/medium.bin";

static constexpr uint64_t TEST_DEVICE = 0x0000123456789ABCULL;
static constexpr uint64_t OTHER_DEVICE = 0x0000CBA987654321ULL;

// Kept off the stack
static system_store_t storeA;
static system_store_t storeB;
static system_store_t readBack;

// The second slot and copy: a line in the middle of health.bin
static constexpr uint8_t TEST_SLOT = 1;
static constexpr uint8_t TEST_COPY = 1;
static constexpr uint32_t TEST_LINE = (uint32_t) TEST_SLOT * DATA_COPIES + TEST_COPY;

static void make_store(system_store_t &store, const uint64_t device, const uint32_t boots, const uint32_t firstReads,
                       const uint32_t readsAgain, const bool damaged) {
    store = {};
    store.device = device;
    store.record.boots = boots;
    store.record.bootsWithoutCard = 1;
    store.record.selfTestBoot = boots - 1;
    store.record.selfTestPassed = 400;
    store.health[TEST_SLOT][TEST_COPY].firstReadsFailed = firstReads;
    store.health[TEST_SLOT][TEST_COPY].readsAgainFailed = readsAgain;
    store.health[TEST_SLOT][TEST_COPY].damaged = damaged;
    store.health[TEST_SLOT][TEST_COPY].headerCopyDamaged[0] = damaged;
    store.health[TEST_SLOT][TEST_COPY].lastCheckBoot = boots;
    store.health[TEST_SLOT][TEST_COPY].lastCheckSound = !damaged;
    // The second own file kept in copies: its first and third copies marked, or its second
    store.record.ownMarks[1] = damaged ? 0x05 : 0x02;
}

// Flips every bit of one byte, so that the line holding it fails its checksum
static bool flip_byte(const char *path, const off_t position) {
    uint8_t byte = 0;
    const int fd = open(path, O_RDWR);

    if (fd < 0) {
        return false;
    }

    const bool read = lseek(fd, position, SEEK_SET) == position && ::read(fd, &byte, 1) == 1;
    byte ^= 0xFF;
    const bool written = read && lseek(fd, position, SEEK_SET) == position && write(fd, &byte, 1) == 1;
    close(fd);

    return written;
}

static void remove_test_stores() {
    unlink(TEST_SYSTEM_A);
    unlink(TEST_HEALTH_A);
    unlink(TEST_SYSTEM_B);
    unlink(TEST_HEALTH_B);
    unlink(TEST_MEDIUM);
}

static void wrap_test_system_store(self_test_t *test) {
    const copy_health_t &line = readBack.health[TEST_SLOT][TEST_COPY];

    make_store(storeA, TEST_DEVICE, 5, 3, 0, true);
    make_store(storeB, TEST_DEVICE, 7, 1, 2, false);

    const bool writtenA = write_system_store(TEST_SYSTEM_A, TEST_HEALTH_A, storeA);
    const bool writtenB = write_system_store(TEST_SYSTEM_B, TEST_HEALTH_B, storeB);

    if (!check_true(test, "two stores written", writtenA && writtenB)) {
        return;
    }

    // Read back
    const bool readA = read_system_store(TEST_SYSTEM_A, TEST_HEALTH_A, &readBack);
    check_true(test, "a store read back", readA);
    check_true(test, "a store read back: its device", readBack.device == TEST_DEVICE);
    check_near(test, "a store read back: boots", readBack.record.boots, 5, 0, "");
    check_near(test, "a store read back: first reads failed", line.firstReadsFailed, 3, 0, "");
    check_true(test, "a store read back: damaged, and its header copy", line.damaged && line.headerCopyDamaged[0]);
    check_true(test, "a store read back: the own copies marked", readBack.record.ownMarks[1] == 0x05 &&
               readBack.record.ownMarks[0] == 0);

    // Nothing written again when nothing changed
    const uint32_t writesBefore = system_store_writes();
    write_system_store(TEST_SYSTEM_A, TEST_HEALTH_A, storeA);
    check_near(test, "the same store written again: nothing written", system_store_writes() - writesBefore, 0, 0,
               " lines");

    // One count changed: one line written
    storeA.health[TEST_SLOT][TEST_COPY].recordsRepaired = 1;
    const uint32_t writesBeforeChange = system_store_writes();
    write_system_store(TEST_SYSTEM_A, TEST_HEALTH_A, storeA);
    check_near(test, "one count changed: one line written", system_store_writes() - writesBeforeChange, 1, 0,
               " lines");

    // Merged: the larger of each count, either mark, the later check
    read_system_store(TEST_SYSTEM_A, TEST_HEALTH_A, &readBack);
    read_system_store(TEST_SYSTEM_B, TEST_HEALTH_B, &storeB);
    merge_system_store(readBack, storeB);
    check_near(test, "merged: the larger boot count", readBack.record.boots, 7, 0, "");
    check_near(test, "merged: the larger first reads failed", line.firstReadsFailed, 3, 0, "");
    check_near(test, "merged: the larger reads again failed", line.readsAgainFailed, 2, 0, "");
    check_true(test, "merged: damaged by either", line.damaged);
    check_true(test, "merged: own copies marked by either", readBack.record.ownMarks[1] == 0x07);
    check_true(test, "merged: the later check, sound", line.lastCheckBoot == 7 && line.lastCheckSound);

    // Another device's store: read, but its device tells it apart
    make_store(storeB, OTHER_DEVICE, 9, 0, 0, false);
    write_system_store(TEST_SYSTEM_B, TEST_HEALTH_B, storeB);
    read_system_store(TEST_SYSTEM_B, TEST_HEALTH_B, &readBack);
    check_true(test, "another device's store: its own device", readBack.device == OTHER_DEVICE);

    // A damaged line: left at zero, the others read
    const off_t lineByte = StoreHeader::bufferLength + TEST_LINE * HealthLine::bufferLength + 3;
    const bool damaged = flip_byte(TEST_HEALTH_A, lineByte);
    test_note(test, "a line of a test store damaged on purpose: the ER0106 and ER1204 lines are expected");
    const uint32_t testMisreads = medium_misreads(MEDIUM_TEST);
    const uint32_t cardMisreads = medium_misreads(MEDIUM_CARD);
    const bool readDamaged = damaged && read_system_store(TEST_SYSTEM_A, TEST_HEALTH_A, &readBack);
    check_true(test, "a damaged line: the store still read", readDamaged);
    check_true(test, "a damaged line: left at zero", line.firstReadsFailed == 0 && !line.damaged);
    check_near(test, "a damaged line: the device record still read", readBack.record.boots, 5, 0, "");

    // The misread counted against the self test's medium, never the navigator's card
    check_near(test, "a damaged line: one misread on the self test's medium",
               medium_misreads(MEDIUM_TEST) - testMisreads, 1, 0, "");
    check_near(test, "a damaged line: none on the card", medium_misreads(MEDIUM_CARD) - cardMisreads, 0, 0, "");
}

// A medium's misreads kept in its medium.bin, and read back; a damaged one read as none
static void wrap_test_medium(self_test_t *test) {
    uint32_t misreads = 0;

    check_true(test, "medium.bin: none there, read as 0", !read_medium_health(TEST_MEDIUM, &misreads) && misreads == 0);
    check_true(test, "medium.bin: 17 misreads written and read back",
               write_medium_health(TEST_MEDIUM, 17) && read_medium_health(TEST_MEDIUM, &misreads) && misreads == 17);

    const uint32_t writesBefore = system_store_writes();
    write_medium_health(TEST_MEDIUM, 17);
    check_near(test, "medium.bin: the same count again, nothing written", system_store_writes() - writesBefore, 0, 0,
               " lines");

    test_note(test, "medium.bin damaged on purpose: the ER0106 and ER1209 lines are expected");
    const bool damaged = flip_byte(TEST_MEDIUM, StoreHeader::bufferLength + 1);
    check_true(test, "medium.bin: damaged, read as 0",
               damaged && !read_medium_health(TEST_MEDIUM, &misreads) && misreads == 0);
}

// Each data file its own place, where its health is kept (the user, 2026-12-18): found by its type and number, and by
// its type and name; each collection's four files in four places of their own
static void test_health_by_file(self_test_t *test) {
    uint32_t wrong = 0;

    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        const data_file_t &file = DATA_FILES[slot];
        wrong += data_file_slot(file.fileType, file.number) == slot ? 0 : 1;
        wrong += data_file_slot_named(file.fileType, file.name) == slot ? 0 : 1;
    }

    check_near(test, "health by file: every data file found at its place, by its number and by its name", wrong, 0, 0,
               " wrong");

    uint32_t shared = 0;

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        const collection_files_t &files = COLLECTIONS[number];
        const uint8_t slots[] = {
            data_file_slot_named(FILE_TYPE_BACKGROUND_WAYPOINTS, files.places),
            data_file_slot_named(FILE_TYPE_BACKGROUND_INDEX, files.index),
            data_file_slot_named(FILE_TYPE_BACKGROUND_LOCATION_INDEX, files.locationIndex),
            data_file_slot_named(FILE_TYPE_BACKGROUND_LOCATION_LISTS, files.locationLists),
        };

        for (const uint8_t slot : slots) {
            shared += slot < DATA_FILE_COUNT && DATA_FILES[slot].number == number ? 0 : 1;
        }

        // A collection seen near alone has no name index, and no place for one
        shared -= files.index == nullptr && slots[1] == DATA_FILE_COUNT ? 1 : 0;
    }

    check_near(test, "health by file: each collection's files at places of their own, of its number", shared, 0, 0,
               " wrong");
    check_true(test, "health by file: a name of no data file has no place",
               data_file_slot_named(FILE_TYPE_BACKGROUND_WAYPOINTS, "none.bin") == DATA_FILE_COUNT);
}

void test_system_store(self_test_t *test) {
    test_health_by_file(test);

    const bool folderMade = use_self_test_files(true);
    use_self_test_files(false);

    if (!check_true(test, "the self test's folder for the test stores", folderMade)) {
        return;
    }

    remove_test_stores();
    wrap_test_system_store(test);
    wrap_test_medium(test);
    remove_test_stores();

    check_true(test, "the device has a boot number", boot_number() > 0 || device_id() != 0);
}
