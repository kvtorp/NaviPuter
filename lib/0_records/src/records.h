//
// Fixed-length file records: the framework the persistence record, the index and the astronomy files build on
//

#ifndef NAVIPUTER_RECORDS_H
#define NAVIPUTER_RECORDS_H
#include <Arduino.h>
#include <unistd.h>
#include <basic_types.h>
#include <logging.h>

// The file types, FILE_TYPE_<NAME>, stored in the first byte of every file header: generated from the NaviFication
// registry by tools/generate_file_formats.py
#include "file_formats_types.h"

/*
 * The working files are the ones the device writes as it works: the observations, the intercepts and fixes, and the
 * result log. There are two sets of them, the navigator's and the self test's, the latter in a folder of its own, so
 * that a test never touches the navigator's work. Each working file has a path in both sets, and working_path gives
 * the one in use. The data files, which are only read, and the persistence record are always the navigator's.
 */
typedef struct working_path_t {
    const char *navigator;
    const char *selfTest;
} working_path_t;

constexpr const char *SELF_TEST_FOLDER = "/sd/navi/test";

// The self test's folder in the flash, for its copies of the flash set's data files: repair is tested on the medium
// the copies are on
constexpr const char *FLASH_SELF_TEST_FOLDER = "/flash/navi/test";

// Switches to the self test's set of working files, making its folder if there is none, or back to the navigator's.
// False if the folder cannot be made; the navigator's set is then kept
bool use_self_test_files(bool selfTest);

// The path of a working file in the set in use
const char *working_path(const working_path_t &path);

// Switches the data copies to the self test's, numbered folders in its folder (made if there are none), or back to
// the navigator's. Only the test of the copies uses its own; every other test reads the navigator's data files. False
// if a folder cannot be made; the navigator's copies are then kept
bool use_test_data_copies(bool selfTest);

// Counts the switches between the navigator's data copies and the self test's
uint32_t data_copies_switched();

// Whether the self test's data copies are in use
bool data_copies_testing();

/*
 * Between the first read of a record that failed and its read again (DataFile): what the self test does there, while
 * it uses its own copies, and nothing otherwise. The test of the read again mends the record on disk in between, as a
 * transient misread would be, while the file is still open: the read again must reach the medium, not a buffer.
 */
typedef void (*data_read_again_hook_t)(const char *path);
void set_data_read_again_hook(data_read_again_hook_t hook);
void data_before_read_again(const char *path);

/*
 * The copies of the data files NaviMeris makes (file hardening, info/file-hardening.md), in the order they are read:
 * the SD set's, each in a numbered folder, /sd/navi/1/ to /sd/navi/<DATA_SET_SD_COPIES>/, then the flash set's,
 * /flash/navi/1/ ... How many is NaviFication's decision (generation.toml). The SD copies span more years; the flash
 * copy survives losing the card. While the self test uses its own copies (use_test_data_copies), every copy is a
 * numbered folder in the self test's folder on its medium instead: /sd/navi/test/1/ ... for the SD set's, and
 * /flash/navi/test/<n>/ for the flash set's, n counting on from the SD copies
 */
constexpr uint8_t DATA_COPIES = DATA_SET_SD_COPIES + DATA_SET_FLASH_COPIES;

// The copies of a data file of this type there are: background information (info/lights.md) on the card's alone, the
// first DATA_SET_SD_COPIES; a master in every copy
constexpr uint8_t data_file_copies(const uint8_t fileType) {
    return file_storage(fileType) == STORAGE_BACKGROUND ? DATA_SET_SD_COPIES : DATA_COPIES;
}

// The longest path of a data file: the folder of a copy, and a file name
constexpr size_t DATA_PATH_LENGTH = 64;

// The folder of a copy, 0 to DATA_COPIES - 1, written into path, such as "/sd/navi/2". False if it does not fit
bool data_copy_folder(uint8_t copy, char *path, size_t size);

// The path of a data file in a copy, written into path, such as "/sd/navi/2/solar.bin". False if it does not fit
bool data_copy_path(uint8_t copy, const char *file, char *path, size_t size);

/*
 * The header copies of a data set (info/file-hardening.md): each card file's header alone, where a damaged header is
 * taken from. The set is that of a copy: /sd/navi/headers/<n>/ for the SD set's, /flash/navi/headers/<n>/ for the
 * flash set's; while the self test uses its own copies, /sd/navi/test/headers-sd/<n>/ and .../headers-flash/<n>/.
 * Derived files, such as the body index, have none: the device rebuilds them.
 */

// How many header copies the set of a data copy has, and the most a set may have
uint8_t data_header_copies(uint8_t copy);
constexpr uint8_t MOST_HEADER_COPIES = 4;
static_assert(DATA_SET_SD_HEADER_COPIES <= MOST_HEADER_COPIES && DATA_SET_FLASH_HEADER_COPIES <= MOST_HEADER_COPIES,
              "MOST_HEADER_COPIES holds the header copies of every set");

// The first copy of the set of copy: header copy marks are kept there
uint8_t data_set_first_copy(uint8_t copy);

// The path of a data file in header copy number, 0 to data_header_copies(copy) - 1, of the set of copy. False if
// there is no such header copy, or the path does not fit
bool data_header_copy_path(uint8_t copy, uint8_t number, const char *file, char *path, size_t size);

// Whether two copies belong to the same data set, the card's or the flash's: their headers are then the same
bool same_data_set(uint8_t copy, uint8_t other);

// The copies laid out by NaviFication's placement (generation.toml, medium and built_from): the card's set first, on
// the card, then the flash's, built by the device from the card's
static_assert(DATA_SET_SD_ON_CARD && !DATA_SET_FLASH_ON_CARD && DATA_SET_FLASH_BUILT_FROM_SD,
              "The copies are laid out as the sd set on the card, then the flash set built from it");

/*
 * The progress of a long reading or writing of a data file, so that the navigator sees it run and does not take it for
 * a device that hangs (the user, 2026-12-23): its name or label, the copy, the records done of total. Told every
 * FILE_PROGRESS_STEP records and at the end; the screen shows it as often as it likes. nullptr tells nothing
 */
typedef void (*file_progress_t)(const char *file, uint8_t copy, uint32_t done, uint32_t total);
constexpr uint32_t FILE_PROGRESS_STEP = 1024;

void set_file_progress(file_progress_t progress);

// Tells the progress to whoever listens: at done 0, every FILE_PROGRESS_STEP, and at done == total
void file_progress(const char *file, uint8_t copy, uint32_t done, uint32_t total);

// Makes every folder of path that is not there, as on an empty or formatted flash; true if they are all there
bool make_parent_folders(const char *path);

// Whether a copy of a file of fileType may take its header from the set its own is built from, the flash's from the
// card's: a file of no span, or of the same span in both sets (data_set_flash_shares_header), as on an empty flash
bool data_header_from_source(uint8_t copy, uint8_t fileType);

/*
 * What the device has found of each copy of each data file since it started (info/file-hardening.md), kept here until
 * the system store keeps it across restarts. The self test's copies have their own, so that its planted faults never
 * mark the navigator's. A copy is marked damaged when a record of it fails twice, its header or length is wrong, or it
 * is missing; repair clears the mark once the copy checks out.
 */
typedef struct copy_health_t {
    uint32_t firstReadsFailed;      // Records not sound on the first read
    uint32_t readsAgainFailed;      // Of them, still not sound when read again
    uint32_t recordsRepaired;       // Records rewritten from another copy
    uint32_t repairsFailed;         // Records no copy held sound, or that could not be written
    bool damaged;                   // Marked for repair
    bool outOfOrder;                // Records sound, but not following each other: compared with another copy
    bool headerCopyDamaged[MOST_HEADER_COPIES];  // The header copies of the copy's set, kept in its first copy
    uint32_t lastCheckBoot;         // The boot of the last file check of the copy (system store), 0 if none
    bool lastCheckSound;            // What that check found
} copy_health_t;

/*
 * The media, and what each knows of itself (info/file-hardening.md): misreads, records whose checksum failed, one
 * count for each medium, the card's kept on the card so that it follows the card into another device. An overall
 * indicator, to look out for a sudden increase. Files are opened with open_file, which notes the medium of each
 * descriptor by its path; the self test's files are a medium of their own, so that its planted faults never count
 * against the navigator's. Counted by every record read (FileRecord), kept by the system store
 */
typedef enum medium_t : uint8_t {
    MEDIUM_OTHER,       // Files in memory, and descriptors not opened with open_file: first, as a zeroed table says
    MEDIUM_CARD,
    MEDIUM_FLASH,
    MEDIUM_TEST         // The self test's files, on either
} medium_t;

constexpr uint8_t MEDIUM_COUNT = 4;

// The medium of a path: /sd/navi/test and /flash/navi/test the self test's
medium_t medium_of_path(const char *path);

// open(), the medium of the descriptor noted by the path
int open_file(const char *path, int flags, int mode = 0);

medium_t medium_of_descriptor(int fd);

// A record read from fd whose checksum failed
void count_misread(int fd);

uint32_t medium_misreads(medium_t medium);

// The count as kept, at startup
void set_medium_misreads(medium_t medium, uint32_t misreads);

// The health of a copy, 0 to DATA_COPIES - 1, of the data file at slot of DATA_FILES (data_file_slot): of the copies
// in use, the navigator's or the self test's. Kept by the file, as a background type has a file for each collection
// (the user, 2026-12-18)
copy_health_t &file_copy_health(uint8_t slot, uint8_t copy);

// The health of a copy of the navigator's, whichever copies are in use: for the system store, which keeps it
copy_health_t &navigator_file_health(uint8_t slot, uint8_t copy);

// The place in DATA_FILES of the data file of fileType and number among the files of the type, a collection's number
// for a background file, else 0; DATA_FILE_COUNT if there is none
uint8_t data_file_slot(uint8_t fileType, uint8_t number = 0);

// The place in DATA_FILES of the data file of fileType so named; DATA_FILE_COUNT if there is none, or name is nullptr
uint8_t data_file_slot_named(uint8_t fileType, const char *name);

/*
 * Whether the card mounted at startup: a decision point of the whole device (info/file-hardening.md). Without it the
 * device runs in flash-only mode, and nothing tries the card: not reading it, not reporting it missing, not repairing
 * it. The flash is always mounted, or reported at startup.
 */
void set_card_mounted(bool mounted);
bool card_mounted();

/*
 * Whether the flash mounted at startup. One that holds data and does not mount is left as it is, never formatted
 * unasked (the user, 2026-12-23): its copies are then out of reach, as the card's without the card, until the
 * navigator formats it (Device > Maintenance > Format flash)
 */
void set_flash_mounted(bool mounted);
bool flash_mounted();

/*
 * The write mark (info/file-hardening.md): the device and the boot of a write, kept in the header of every file the
 * device writes of its own. Compared between the card and the flash when the card mounts, it tells which copy is the
 * newer. Set at startup by the system store; zero until then.
 */
typedef struct write_mark_t {
    uint64_t device;    // The chip's MAC address, 48 bits
    uint32_t boot;      // The boot number, counted by the system store
} write_mark_t;

void set_write_mark(const write_mark_t &mark);
write_mark_t current_write_mark();

// Whether any copy of any data file, or any header copy, is marked damaged
bool copies_damaged();

// Whether two files hold the same bytes; false if either cannot be read
bool same_bytes(const char *pathA, const char *pathB);

// A file copied whole over another, made afresh, in a row: appended, the only write LittleFS makes cheaply. Synced
bool copy_whole_file(const char *fromPath, const char *toPath);

// Whether a file is there, on any medium. access() is not implemented by the LittleFS of the flash, where it always
// fails, as if nothing were there; opening the file works on the card and the flash alike
bool file_exists(const char *path);

/*
 * The files of the device's own (info/file-hardening.md), kept by their storage class (file_storage, generated from
 * NaviFication). Each is named by its path on the card; its flash copy is the same path under /flash/. A file that
 * costs much to lose (high loss) is written to both media: with the card mounted, the card's copy is the primary and
 * the flash's the mirror. Every other lives on the card alone, and in the flash only without the card. In flash-only
 * mode the flash's copy is the only one. When the card mounts, reconcile_own_files sees to the flash's copies.
 */
typedef struct own_file_t {
    int primary = -1;
    int mirror = -1;
} own_file_t;

// The flash copy's path of a file on the card: /sd/... made /flash/... False if it is not on the card, or too long
bool flash_path_of(const char *cardPath, char *path, size_t size);

// Whether a file of this type is written to the card and the flash both, by its storage class
bool kept_on_both_media(uint8_t fileType);

/*
 * Opens the copies in use read-write, each made if missing when create is given: the card's and, for a file kept on
 * both media, the flash's as its mirror; without the card, the flash's alone. primary is -1 if none could be opened
 */
own_file_t open_own_file(const char *cardPath, uint8_t fileType, bool create);

void close_own_file(own_file_t &file);

// Whether either copy is there: the card's only when the card is mounted
bool own_file_exists(const char *cardPath);

// Removes both copies; true if none is left
bool unlink_own_file(const char *cardPath);

// Starts a file over: both copies closed, removed and made again, empty, so that no line of the old file is left past
// the new header. file holds the new copies; false if they could not be made
bool restart_own_file(own_file_t &file, const char *cardPath, uint8_t fileType);

// Whether a copy of the file in use begins with this file type, the first byte of every header: false when no copy
// does, as for a file of before a change of layout, whose type id is retired. A header damaged elsewhere still has it
bool own_file_of_type(const char *cardPath, uint8_t fileType);

// Whether the file at path begins with this file type, the first byte of every header
bool file_of_type(const char *path, uint8_t fileType);

// Keeps the flash copy of a file apart for the rest of the session, until the navigator chooses what becomes of it
// (own_choices_pending, file_check.h): it is neither read nor written
void keep_flash_copy_apart(const char *cardPath);
bool flash_copy_kept_apart(const char *cardPath);

// Brings every flash copy kept apart back into use: for the self test, after its test of another device's copy
void bring_flash_copies_back();

// Whether a data copy is on a medium in use: the card's only when the card is mounted, the flash's when the flash is
bool data_copy_reachable(uint8_t copy);

/*
 * The places of the result log, the history (info/file-hardening.md): on the card in as many copies as the SD set of
 * masters, /sd/navi/history/<n>/; without the card, in the flash, /flash/navi/history/, until the card comes back; and
 * the last result alone, always in the flash, /flash/navi/last/. While the self test uses its own files, each is in
 * the self test's folder on its medium instead
 */
constexpr uint8_t RESULT_LOG_CARD_COPIES = DATA_SET_SD_COPIES;
constexpr uint8_t RESULT_LOG_FLASH = RESULT_LOG_CARD_COPIES;
constexpr uint8_t RESULT_LOG_LAST = RESULT_LOG_CARD_COPIES + 1;
constexpr uint8_t RESULT_LOG_PLACES = RESULT_LOG_CARD_COPIES + 2;

// The path of a file of the result log at a place, its folder made if it is not there. False if it cannot be
bool result_log_path(uint8_t place, const char *file, char *path, size_t size);

// Whether a place of the result log is on a medium in use: the card's only when the card is mounted
bool result_log_reachable(uint8_t place);

/*
 * The own files kept in several copies, by their storage class: the history's files, the result log's three and the
 * time log, at every place of the result log, and the high-loss waypoints, routes and compass log, on the card and in the flash. A mark for each copy that is to
 * be rebuilt from another: set by the file check, cleared by the repair, kept by the system store across restarts
 * (the masters' marks are copy_health's). The self test's files have marks of their own, so that its planted faults
 * never mark the navigator's. copy: for the history its place; for a high-loss file 0 the card's copy, 1 the flash's
 */
constexpr uint8_t MULTI_COPY_TYPES[] = { FILE_TYPE_RESULTS, FILE_TYPE_RESULT_OBSERVATIONS, FILE_TYPE_RESULT_INTERCEPTS,
                                         FILE_TYPE_WAYPOINTS, FILE_TYPE_ROUTES, FILE_TYPE_TIME_LOG,
                                         FILE_TYPE_COMPASS_LOG };
constexpr uint8_t MULTI_COPY_COUNT = sizeof(MULTI_COPY_TYPES) / sizeof(MULTI_COPY_TYPES[0]);
constexpr uint8_t MOST_OWN_COPIES = 8;      // The marks of a file are the bits of a byte

// The room the system store keeps for the marks, a byte a file: more than are used, so that a file added to them does
// not change its layout
constexpr uint8_t MOST_MULTI_COPY_TYPES = 8;
static_assert(MULTI_COPY_COUNT <= MOST_MULTI_COPY_TYPES, "the system store keeps the marks of 8 files at most");
constexpr uint8_t OWN_COPY_CARD = 0;
constexpr uint8_t OWN_COPY_FLASH = 1;

static_assert(RESULT_LOG_PLACES <= MOST_OWN_COPIES, "the places of the result log are the bits of a byte");
static_assert(file_storage(FILE_TYPE_RESULTS) == STORAGE_HISTORY &&
              file_storage(FILE_TYPE_RESULT_OBSERVATIONS) == STORAGE_HISTORY &&
              file_storage(FILE_TYPE_RESULT_INTERCEPTS) == STORAGE_HISTORY &&
              file_storage(FILE_TYPE_WAYPOINTS) == STORAGE_HIGH_LOSS &&
              file_storage(FILE_TYPE_ROUTES) == STORAGE_HIGH_LOSS && file_storage(FILE_TYPE_TIME_LOG) == STORAGE_HISTORY,
              "the own files kept in several copies are those of the history and high-loss classes");

bool own_copy_marked(uint8_t fileType, uint8_t copy);
void mark_own_copy(uint8_t fileType, uint8_t copy, bool marked);

// The navigator's marks of the file of MULTI_COPY_TYPES[slot], one bit a copy: for the system store, which keeps them
uint8_t navigator_own_marks(uint8_t slot);
void set_navigator_own_marks(uint8_t slot, uint8_t marks);

// The place the history is written to first: the card's first copy, or the flash's without the card
uint8_t result_log_history();

class UbxChecksum {
public:
    void reset();

    void update(const uint8_t *buffer, size_t length);

    void update(uint8_t b);

    bool check(uint8_t verify_A, uint8_t verify_B) const;

    uint8_t checkA = 0;
    uint8_t checkB = 0;
};


template<size_t SIZE, size_t HEADER_SIZE>
class FileRecord {
public:
    virtual ~FileRecord() = default;

    void setFileDescriptor(const int fd) {
        fileDescriptor = fd;
        if (state == RecordState::Synced) {
            state = RecordState::Updated;
        }
    }

    RecordState getState() const {
        return state;
    }

    /*
     * The other medium's copy of a file of the device's own (open_own_file): written with every save, and read when
     * the record is not sound in the primary. -1 for none
     */
    void setMirror(const int fd) {
        mirrorDescriptor = fd;
    }

    void setFileDescriptors(const own_file_t &file) {
        setFileDescriptor(file.primary);
        setMirror(file.mirror);
    }

    // The record at index, from the primary, else from the mirror if there is one
    void readAt(const uint32_t index) {
        if (state != RecordState::Empty) {
            LOG_ERROR("ER0101", "Wrong state for readAt");
            return;
        }

        readAtFrom(fileDescriptor, index);

        // The other medium's copy, if it holds the record: a new file holds nothing in either
        if (state == RecordState::Synced || !mirrorHolds(index)) {
            return;
        }

        reset();
        readAtFrom(mirrorDescriptor, index);

        if (state == RecordState::Synced) {
            LOG_ERROR("ER0135", "Record %lu not sound in the primary, read from the other medium's copy",
                      (unsigned long) index);
        }
    }

    void readNext() {
        readNextFrom(fileDescriptor);
    }

protected:
    void readAtFrom(const int fd, const uint32_t index) {
        off_t position = 0;

        if (!positionAt(index, &position)) {
            LOG_ERROR("ER0146", "Record %lu is past the reach of a file position", (unsigned long) index);
            state = RecordState::Corrupt;
            return;
        }

        // Compared, not tested for -1: a failed seek leaves the position where it was, and the next record there
        // would pass its checksum at the wrong index
        const off_t foundPosition = lseek(fd, position, SEEK_SET);

        if (foundPosition != position) {
            LOG_ERROR("ER0102", "Could not go to position %lu", (unsigned long) position);
            state = RecordState::Corrupt;
            return;
        }

        readNextFrom(fd);

        if (state != RecordState::Synced) {
            return;
        }

        if (!isAt(index)) {
            LOG_ERROR("ER0103", "Index mismatch");
            state = RecordState::Corrupt;
            return;
        }
    }

    void readNextFrom(const int fd) {
        size_t totalBytesRead = 0;

        if (state != RecordState::Empty) {
            LOG_ERROR("ER0104", "Wrong state for readNext");
            return;
        }

        state = RecordState::Corrupt;

        while (totalBytesRead < bufferLength) {
            ssize_t readBytes = read(fd, (buffer + totalBytesRead), bufferLength - totalBytesRead);

            if (readBytes <= 0) {
                LOG_ERROR("ER0105", "File read error");
                return;
            }

            totalBytesRead = totalBytesRead + readBytes;
        }

        computeChecksum();

        if (!checksum.check(buffer[bufferLength - 2], buffer[bufferLength - 1])) {
            LOG_ERROR("ER0106", "Checksum did not check");
            count_misread(fd);
            return;
        }

        state = RecordState::Synced;
    }

public:
    // Saves the record into the file of fd, where its fields and the header put it: for repair, a record read from one
    // copy and written into another (law 3). Pointed at another file, it is no longer known to be there: Updated
    void saveInto(const int fd, const bool flush = true) {
        setFileDescriptor(fd);
        save(flush);
    }

    // Whether two records hold the same fields, the checksum left out: one read from another copy and given its place
    bool sameFields(const FileRecord &other) const {
        return memcmp(buffer, other.buffer, bufferLength - 2) == 0;
    }

    // Whether two records hold the same bytes, checksum included: copies of one header, such as
    bool sameContent(const FileRecord &other) const {
        return memcmp(buffer, other.buffer, bufferLength) == 0;
    }

    void reset() {
        memset(buffer, 0, bufferLength);
        checksum.reset();
        state = RecordState::Empty;
    }

    static constexpr size_t bufferLength = SIZE;
    static constexpr size_t headerLength = HEADER_SIZE;

protected:

    int fileDescriptor = -1;
    int mirrorDescriptor = -1;
    UbxChecksum checksum = UbxChecksum();
    RecordState state = RecordState::Empty;
    uint8_t buffer[SIZE] = {};

    template<typename T>
    T getField(size_t index) const {
        T result{};

        if (state == RecordState::Empty || state == RecordState::Corrupt) {
            LOG_ERROR("ER0107", "Wrong state for getField");
            return result;
        }

        if (index + sizeof(T) + 2 > bufferLength) {
            LOG_ERROR("ER0108", "Trying to read beyond end of buffer");
            return result;
        }

        memcpy(&result, buffer + index, sizeof(T));

        return result;
    }

    template<typename T>
    void setField(size_t index, const T value) {
        /*
        if (state != RecordState::Empty && state != RecordState::New) {
            log_text("Wrong state for setField\n");
            return;
        }*/

        if (index + sizeof(T) + 2 > bufferLength) {
            LOG_ERROR("ER0109", "Trying to set value beyond end of buffer");
            return;
        }

        memcpy(buffer + index, &value, sizeof(T));

        state = RecordState::New;
    }

    template<typename T>
    void updateField(size_t index, const T value) {
        /* if (state != RecordState::New && state != RecordState::Updated && state != RecordState::Synced) {
            log_text("Wrong state for updateField\n");
            return;
        } */

        if (index + sizeof(T) + 2 > bufferLength) {
            LOG_ERROR("ER0110", "Trying to update value beyond end of buffer");
            return;
        }

        memcpy(buffer + index, &value, sizeof(T));

        state = ( state == RecordState::New ? RecordState::New : RecordState::Updated );
    }

    float getFloat(const size_t index) const { return getField<float>(index); }
    double getDouble(const size_t index) const { return getField<double>(index); }
    uint8_t getByte(const size_t index) const { return getField<uint8_t>(index); }
    uint16_t getShort(const size_t index) const { return getField<uint16_t>(index); }
    uint32_t getInteger(const size_t index) const { return getField<uint32_t>(index); }
    uint32_t get24BitInteger(const size_t index) const {
        if (index + 3 + 2 > bufferLength) {
            LOG_ERROR("ER0111", "Trying to read 24 bit integer beyond end of buffer");
            return 0;
        }

        return getByte(index) + (getByte(index + 1) << 8) + (getByte(index + 2) << 16);
    }
    file_string getString(const size_t index) const {
        file_string result;

        memset(&result, 0, FILE_STRING_LENGTH + 1);
        memcpy(&result, buffer + index, FILE_STRING_LENGTH);

        return result;
    }

    // A text field of another length than a name's, T a file_text_<length> (file_formats_types.h): its characters,
    // the terminator left
    template<typename T>
    T getText(const size_t index) const {
        T result = {};
        constexpr size_t length = sizeof(result.buffer) - 1;

        if (index + length + 2 > bufferLength) {
            LOG_ERROR("ER0148", "Trying to read text beyond end of buffer");
            return result;
        }

        memcpy(result.buffer, buffer + index, length);
        return result;
    }

    void setFloat(const size_t index, const float f) { setField<float>(index, f); }
    void setDouble(const size_t index, const double d) { setField<double>(index, d); }
    void setByte(const size_t index, const uint8_t b)  { setField<uint8_t>(index, b); }
    void setShort(const size_t index, const uint16_t s) { setField<uint16_t>(index, s); }
    void setInteger(const size_t index, const uint32_t i) { setField<uint32_t>(index, i); }
    void set24BitInteger(const size_t index, const uint32_t i24) {
        if (index + 3 + 2 > bufferLength) {
            LOG_ERROR("ER0112", "Trying to set 24 bit integer beyond end of buffer");
            return;
        }

        setByte(index, i24 & 0xff);
        setByte(index + 1, (i24 >> 8) & 0xff);
        setByte(index + 2, (i24 >> 16) & 0xff);
    }

    void setString(const size_t index, const file_string s) {
        if (state != RecordState::Empty && state != RecordState::New) {
            LOG_ERROR("ER0113", "Wrong state for setString");
            return;
        }

        if (index + FILE_STRING_LENGTH + 2 > bufferLength) {
            LOG_ERROR("ER0114", "Trying to set string beyond end of buffer");
            return;
        }

        memcpy(buffer + index, &s, FILE_STRING_LENGTH);

        state = RecordState::New;
    }


    void updateFloat(const size_t index, const float f) { updateField<float>(index, f); }
    void updateDouble(const size_t index, const double d) { updateField<double>(index, d); }
    void updateByte(const size_t index, const uint8_t b) { updateField<uint8_t>(index, b); }
    void updateShort(const size_t index, const uint16_t s) { updateField<uint16_t>(index, s); }
    void updateInteger(const size_t index, const uint32_t i) { updateField<uint32_t>(index, i); }
    void update24BitInteger(const size_t index, const uint32_t i24) {
        if (index + 3 + 2 > bufferLength) {
            LOG_ERROR("ER0115", "Trying to update 24 bit integer beyond end of buffer");
            return;
        }

        updateByte(index, i24 & 0xff);
        updateByte(index + 1, (i24 >> 8) & 0xff);
        updateByte(index + 2, (i24 >> 16) & 0xff);
    }
    template<typename T>
    void updateText(const size_t index, const T &text) {
        constexpr size_t length = sizeof(text.buffer) - 1;

        if (state != RecordState::New && state != RecordState::Updated && state != RecordState::Synced) {
            LOG_ERROR("ER0149", "Wrong state for updateText");
            return;
        }

        if (index + length + 2 > bufferLength) {
            LOG_ERROR("ER0150", "Trying to update text beyond end of buffer");
            return;
        }

        memcpy(buffer + index, text.buffer, length);
        state = ( state == RecordState::New ? RecordState::New : RecordState::Updated );
    }

    void updateString(size_t index, const file_string s) {
        if (state != RecordState::New && state != RecordState::Updated && state != RecordState::Synced) {
            LOG_ERROR("ER0116", "Wrong state for updateString");
            return;
        }

        if (index + FILE_STRING_LENGTH + 2 > bufferLength) {
            LOG_ERROR("ER0117", "Trying to update string beyond end of buffer");
            return;
        }

        memcpy(buffer + index, &s, FILE_STRING_LENGTH);

        state = ( state == RecordState::New ? RecordState::New : RecordState::Updated );
    }

public:
    /*
     * The byte position of the record at index, computed in 64 bits so that index * bufferLength cannot wrap. False if
     * the record would end past what a file position reaches: off_t, signed 32 bits on the device, short of FAT's 4 GB
     */
    static bool positionAt(const uint32_t index, off_t *position) {
        const uint64_t at = (uint64_t) headerLength + (uint64_t) index * bufferLength;
        const uint64_t reach = ((uint64_t) 1 << (8 * sizeof(off_t) - 1)) - 1;

        if (at + bufferLength > reach) {
            return false;
        }

        *position = (off_t) at;
        return true;
    }


protected:
    // The position of this record, where its fields put it: as positionAt
    bool filePosition(off_t *position) const {
        return positionAt(getIndex(), position);
    }

    virtual uint32_t getIndex() const = 0;

    // Whether the record belongs at index: its own index, and, in a generated layout whose index rule has more than one
    // term, its key fields within their bounds (NaviFication), so that a record with the right index for another place,
    // such as body 1, day 400 for body 2, day 35 in a file of 365 days, is not taken for the record asked for
    virtual bool isAt(const uint32_t index) const {
        return getIndex() == index;
    }

    // flush false leaves the flush to the caller: for many lines appended in a row, synced once before the header
    void save(const bool flush = true) {
        size_t totalBytesWritten = 0;

        if (state != RecordState::New && state != RecordState::Updated) {
            // Re-saving a saved record is not an error
            if ( state != RecordState::Synced ) {
                LOG_ERROR("ER0118", "Wrong state for saving");
            }
            return;
        }

        computeChecksum();
        buffer[bufferLength - 2] = checksum.checkA;
        buffer[bufferLength - 1] = checksum.checkB;

        off_t position = 0;

        if (!filePosition(&position)) {
            LOG_ERROR("ER0147", "Record %lu is past the reach of a file position, not saved",
                      (unsigned long) getIndex());
            return;
        }

        const off_t foundPosition = lseek(fileDescriptor, position, SEEK_SET);

        if (foundPosition != position) {
            LOG_ERROR("ER0119", "File seek error");
            return;
        }



        while (totalBytesWritten < bufferLength) {
            ssize_t writtenBytes = write(fileDescriptor, buffer + totalBytesWritten, bufferLength - totalBytesWritten);

            if (writtenBytes <= 0) {
                LOG_ERROR("ER0120", "File write error");
                return;
            }

            totalBytesWritten = totalBytesWritten + writtenBytes;
        }

        if (flush) {
            const int syncedFile = fsync(fileDescriptor);

            if (syncedFile != 0) {
                LOG_ERROR("ER0121", "Sync ambiguous");
            }
        }

        // The other medium's copy, the same bytes at the same place: a failure there leaves the primary saved
        writeMirror(flush);

        state = RecordState::Synced;
    }

    // Whether there is a mirror, holding the bytes of the record at index
    bool mirrorHolds(const uint32_t index) const {
        off_t position = 0;

        return mirrorDescriptor >= 0 && positionAt(index, &position) &&
               lseek(mirrorDescriptor, 0, SEEK_END) >= position + (off_t) bufferLength;
    }

    void writeMirror(const bool flush) {
        if (mirrorDescriptor < 0) {
            return;
        }

        off_t position = 0;
        const bool found = filePosition(&position) && lseek(mirrorDescriptor, position, SEEK_SET) == position;
        const bool written = found && write(mirrorDescriptor, buffer, bufferLength) == (ssize_t) bufferLength;
        const bool synced = written && (!flush || fsync(mirrorDescriptor) == 0);

        if (!synced) {
            LOG_ERROR("ER0136", "The other medium's copy of a record could not be written");
        }
    }

    void computeChecksum() {
        checksum.reset();
        checksum.update(buffer, bufferLength - 2);
    }

};

template<size_t SIZE>
class HeaderRecord : public FileRecord<SIZE, 0> {
public:

    // The header, from the primary, else from the mirror if there is one
    void read() {
        if (this->state != RecordState::Empty) {
            LOG_ERROR("ER0122", "Wrong state for header read");
            return;
        }

        readFrom(this->fileDescriptor);

        // The other medium's copy, if it holds the header: a new file holds nothing in either
        if (this->state == RecordState::Synced || !this->mirrorHolds(0)) {
            return;
        }

        this->reset();
        readFrom(this->mirrorDescriptor);

        if (this->state == RecordState::Synced) {
            LOG_ERROR("ER0137", "Header not sound in the primary, read from the other medium's copy");
        }
    }

private:
    void readFrom(const int fd) {
        const off_t foundPosition = lseek(fd, 0, SEEK_SET);

        if (foundPosition != 0) {
            this->state = RecordState::Corrupt;
            return;
        }

        this->readNextFrom(fd);
    }

protected:
    uint32_t getIndex() const override { return 0; }
};

/*
 * A header carrying the write mark, in the ten bytes before its checksum: the device, 48 bits as 16 and 32, then the
 * boot. markWrite() is called before a write: the header in memory is compared with the current mark, and saved only
 * when it changes, at most once a boot: a random write costs about 5 ms.
 */
template<size_t SIZE>
class MarkedHeader : public HeaderRecord<SIZE> {
public:
    static constexpr size_t MARK_OFFSET = SIZE - 2 - 10;

    write_mark_t getWriteMark() const {
        write_mark_t mark;
        mark.device = ((uint64_t) this->template getField<uint16_t>(MARK_OFFSET) << 32) |
                      this->template getField<uint32_t>(MARK_OFFSET + 2);
        mark.boot = this->template getField<uint32_t>(MARK_OFFSET + 6);

        return mark;
    }

    // The current mark into the header, if it holds another: true if it changed, and the header must be saved
    bool markWrite() {
        const write_mark_t now = current_write_mark();
        const write_mark_t held = getWriteMark();

        if (held.device == now.device && held.boot == now.boot) {
            return false;
        }

        this->template updateField<uint16_t>(MARK_OFFSET, (uint16_t) (now.device >> 32));
        this->template updateField<uint32_t>(MARK_OFFSET + 2, (uint32_t) now.device);
        this->template updateField<uint32_t>(MARK_OFFSET + 6, now.boot);
        return true;
    }
};

template<size_t SIZE, size_t HEADER_SIZE>
class LineRecord : public FileRecord<SIZE, HEADER_SIZE> {

protected:
    uint32_t getIndex() const override = 0;
};

#endif //NAVIPUTER_RECORDS_H
