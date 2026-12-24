#include "records.h"
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>

static bool selfTestFiles = false;
static bool testDataCopies = false;
static uint32_t switches = 0;
static data_read_again_hook_t readAgainHook = nullptr;
static file_progress_t progressListener = nullptr;

// The health of every copy of every data file, in the order of DATA_FILES: the navigator's copies, then the self
// test's
static copy_health_t health[2][DATA_FILE_COUNT][DATA_COPIES] = {};
static copy_health_t healthOverflow = {};
static bool cardMounted = false;
static bool flashMounted = true;
static write_mark_t writeMark = {};


// A folder, made if it is not there. On the flash, where access() always fails, mkdir finds it there instead
static bool make_folder(const char *folder) {
    const bool folderExists = access(folder, F_OK) == 0;
    const int madeFolder = folderExists ? 0 : mkdir(folder, 0777);

    return madeFolder == 0 || errno == EEXIST;
}

void set_file_progress(const file_progress_t progress) {
    progressListener = progress;
}

void file_progress(const char *file, const uint8_t copy, const uint32_t done, const uint32_t total) {
    const bool due = done % FILE_PROGRESS_STEP == 0 || done == total;

    if (progressListener != nullptr && due) {
        progressListener(file, copy, done, total);
    }
}

bool make_parent_folders(const char *path) {
    char folder[DATA_PATH_LENGTH];
    const size_t length = strlen(path);
    bool made = length < sizeof(folder);

    // Each folder on the way, past the medium's own: /flash/navi, then /flash/navi/1
    for (size_t at = 1; made && at < length; at++) {
        if (path[at] != '/') {
            continue;
        }

        memcpy(folder, path, at);
        folder[at] = 0;
        const bool medium = strcmp(folder, "/sd") == 0 || strcmp(folder, "/flash") == 0 || strcmp(folder, "/ram") == 0;
        made = medium || make_folder(folder);
    }

    if (!made) {
        LOG_ERROR("ER0151", "The folders of %s could not be made", path);
    }

    return made;
}

uint8_t data_header_copies(const uint8_t copy) {
    return copy < DATA_SET_SD_COPIES ? DATA_SET_SD_HEADER_COPIES : DATA_SET_FLASH_HEADER_COPIES;
}

// The folder of the header copies of the set of copy, such as "/flash/navi/headers"
static bool header_copies_folder(const uint8_t copy, char *path, const size_t size) {
    const bool onCard = copy < DATA_SET_SD_COPIES;

    const int length = testDataCopies
        ? snprintf(path, size, "%s/headers-%s", onCard ? SELF_TEST_FOLDER : FLASH_SELF_TEST_FOLDER,
                   onCard ? "sd" : "flash")
        : snprintf(path, size, "%s", onCard ? "/sd/navi/headers" : "/flash/navi/headers");

    return copy < DATA_COPIES && length >= 0 && (size_t) length < size;
}

// The folder of header copy number of the set of copy, such as "/flash/navi/headers/1"
static bool header_copy_folder(const uint8_t copy, const uint8_t number, char *path, const size_t size) {
    const bool setFolderMade = number < data_header_copies(copy) && header_copies_folder(copy, path, size);

    if (!setFolderMade) {
        return false;
    }

    const size_t setLength = strlen(path);
    const int length = snprintf(path + setLength, size - setLength, "/%u", (unsigned) number + 1);

    return length >= 0 && (size_t) length < size - setLength;
}

bool use_self_test_files(const bool selfTest) {
    if (!selfTest) {
        selfTestFiles = false;
        return true;
    }

    // On both media: the self test's working files have their flash copies too
    const bool cardFolderMade = make_folder(SELF_TEST_FOLDER);
    const bool flashFolderMade = make_folder(FLASH_SELF_TEST_FOLDER);

    if (!cardFolderMade || !flashFolderMade) {
        LOG_ERROR("ER0127", "Self test folder %s or %s could not be made", SELF_TEST_FOLDER, FLASH_SELF_TEST_FOLDER);
        return false;
    }

    selfTestFiles = true;
    return true;
}

const char *working_path(const working_path_t &path) {
    return selfTestFiles ? path.selfTest : path.navigator;
}

bool use_test_data_copies(const bool selfTest) {
    char folder[DATA_PATH_LENGTH];

    // The navigator's copies while the folders are made: a failure leaves them in use
    switches += testDataCopies ? 1 : 0;
    testDataCopies = false;

    if (!selfTest) {
        return true;
    }

    const bool selfTestFolderMade = use_self_test_files(true);
    use_self_test_files(false);

    if (!selfTestFolderMade) {
        return false;
    }

    // The flash's test folder, which the numbered ones of the flash set go in
    const bool flashFolderMade = DATA_SET_FLASH_COPIES == 0 || make_folder(FLASH_SELF_TEST_FOLDER);

    if (!flashFolderMade) {
        LOG_ERROR("ER0134", "Self test folder %s could not be made", FLASH_SELF_TEST_FOLDER);
        return false;
    }

    testDataCopies = true;

    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        const bool folderNamed = data_copy_folder(copy, folder, sizeof(folder));
        const bool folderMade = folderNamed && make_folder(folder);

        if (!folderMade) {
            LOG_ERROR("ER0130", "Self test data copy folder %s could not be made", folder);
            testDataCopies = false;
            return false;
        }
    }

    // The header copies' folders, of each set that has them: headers-<set>, then the numbered ones in it
    for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            const bool setFolderMade = header_copies_folder(copy, folder, sizeof(folder)) && make_folder(folder);
            const bool folderMade = setFolderMade && header_copy_folder(copy, number, folder, sizeof(folder)) &&
                                    make_folder(folder);

            if (!folderMade) {
                LOG_ERROR("ER0131", "Self test header copy folder %s could not be made", folder);
                testDataCopies = false;
                return false;
            }
        }
    }

    // Fresh copies are made for each test: what was found of the last ones is forgotten
    memset(health[1], 0, sizeof(health[1]));

    switches++;
    return true;
}

bool data_header_copy_path(const uint8_t copy, const uint8_t number, const char *file, char *path, const size_t size) {
    const bool folderMade = header_copy_folder(copy, number, path, size);
    const size_t folderLength = folderMade ? strlen(path) : 0;
    const int length = folderMade ? snprintf(path + folderLength, size - folderLength, "/%s", file) : -1;

    if (length < 0 || (size_t) length >= size - folderLength) {
        LOG_ERROR("ER0132", "No path for %s in header copy %u of data copy %u", file, (unsigned) number + 1,
                  (unsigned) copy + 1);
        return false;
    }

    return true;
}

uint32_t data_copies_switched() {
    return switches;
}

bool data_copies_testing() {
    return testDataCopies;
}

void set_data_read_again_hook(const data_read_again_hook_t hook) {
    readAgainHook = hook;
}

void data_before_read_again(const char *path) {
    if (!testDataCopies || readAgainHook == nullptr) {
        return;
    }

    readAgainHook(path);
}

bool data_copy_folder(const uint8_t copy, char *path, const size_t size) {
    const bool onCard = copy < DATA_SET_SD_COPIES;
    const unsigned number = onCard ? copy + 1 : copy - DATA_SET_SD_COPIES + 1;

    const char *testFolder = onCard ? SELF_TEST_FOLDER : FLASH_SELF_TEST_FOLDER;
    const int length = testDataCopies ? snprintf(path, size, "%s/%u", testFolder, (unsigned) copy + 1)
                                     : snprintf(path, size, "%s/%u", onCard ? "/sd/navi" : "/flash/navi", number);

    if (copy >= DATA_COPIES || length < 0 || (size_t) length >= size) {
        LOG_ERROR("ER0128", "No folder for data copy %u", (unsigned) copy + 1);
        return false;
    }

    return true;
}

bool data_copy_path(const uint8_t copy, const char *file, char *path, const size_t size) {
    const bool folderMade = data_copy_folder(copy, path, size);

    if (!folderMade) {
        return false;
    }

    const size_t folderLength = strlen(path);
    const int length = snprintf(path + folderLength, size - folderLength, "/%s", file);

    if (length < 0 || (size_t) length >= size - folderLength) {
        LOG_ERROR("ER0129", "The path of %s in data copy %u is too long", file, (unsigned) copy + 1);
        return false;
    }

    return true;
}

bool same_data_set(const uint8_t copy, const uint8_t other) {
    return (copy < DATA_SET_SD_COPIES) == (other < DATA_SET_SD_COPIES);
}

bool data_header_from_source(const uint8_t copy, const uint8_t fileType) {
    return copy >= DATA_SET_SD_COPIES && copy < DATA_COPIES && data_set_flash_shares_header(fileType);
}

uint8_t data_set_first_copy(const uint8_t copy) {
    return copy < DATA_SET_SD_COPIES ? 0 : DATA_SET_SD_COPIES;
}

uint8_t data_file_slot(const uint8_t fileType, const uint8_t number) {
    uint8_t slot = 0;

    while (slot < DATA_FILE_COUNT && (DATA_FILES[slot].fileType != fileType || DATA_FILES[slot].number != number)) {
        slot++;
    }

    return slot;
}

uint8_t data_file_slot_named(const uint8_t fileType, const char *name) {
    uint8_t slot = name == nullptr ? DATA_FILE_COUNT : 0;

    while (slot < DATA_FILE_COUNT &&
           (DATA_FILES[slot].fileType != fileType || strcmp(DATA_FILES[slot].name, name) != 0)) {
        slot++;
    }

    return slot;
}

static copy_health_t &health_in(const uint8_t bank, const uint8_t slot, const uint8_t copy) {
    if (slot >= DATA_FILE_COUNT || copy >= DATA_COPIES) {
        LOG_ERROR("ER0133", "No health kept for data file %u, copy %u", (unsigned) slot, (unsigned) copy + 1);
        healthOverflow = {};
        return healthOverflow;
    }

    return health[bank][slot][copy];
}

copy_health_t &file_copy_health(const uint8_t slot, const uint8_t copy) {
    return health_in(testDataCopies ? 1 : 0, slot, copy);
}

copy_health_t &navigator_file_health(const uint8_t slot, const uint8_t copy) {
    return health_in(0, slot, copy);
}

void set_card_mounted(const bool mounted) {
    cardMounted = mounted;
}

bool card_mounted() {
    return cardMounted;
}

void set_flash_mounted(const bool mounted) {
    flashMounted = mounted;
}

bool flash_mounted() {
    return flashMounted;
}

void set_write_mark(const write_mark_t &mark) {
    writeMark = mark;
}

write_mark_t current_write_mark() {
    return writeMark;
}

bool copies_damaged() {
    const uint8_t bank = testDataCopies ? 1 : 0;
    bool damaged = false;

    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            // A card copy's marks wait for the card, in flash-only mode
            if (copy < DATA_SET_SD_COPIES && !cardMounted) {
                continue;
            }

            const copy_health_t &copyHealth = health[bank][slot][copy];
            damaged = damaged || copyHealth.damaged;

            for (const bool headerCopyDamaged : copyHealth.headerCopyDamaged) {
                damaged = damaged || headerCopyDamaged;
            }
        }
    }

    return damaged;
}

// ************** The marks of the own files kept in several copies

// The navigator's, and the self test's
static uint8_t ownMarks[2][MULTI_COPY_COUNT] = {};

static uint8_t multi_copy_slot(const uint8_t fileType) {
    uint8_t slot = 0;

    while (slot < MULTI_COPY_COUNT && MULTI_COPY_TYPES[slot] != fileType) {
        slot++;
    }

    return slot;
}

bool own_copy_marked(const uint8_t fileType, const uint8_t copy) {
    const uint8_t slot = multi_copy_slot(fileType);

    return slot < MULTI_COPY_COUNT && copy < MOST_OWN_COPIES && (ownMarks[selfTestFiles ? 1 : 0][slot] >> copy & 1);
}

void mark_own_copy(const uint8_t fileType, const uint8_t copy, const bool marked) {
    const uint8_t slot = multi_copy_slot(fileType);

    if (slot == MULTI_COPY_COUNT || copy >= MOST_OWN_COPIES) {
        LOG_ERROR("ER0145", "No mark kept for file type %u, copy %u", (unsigned) fileType, (unsigned) copy + 1);
        return;
    }

    uint8_t &marks = ownMarks[selfTestFiles ? 1 : 0][slot];
    marks = marked ? marks | (uint8_t) (1 << copy) : marks & (uint8_t) ~(1 << copy);
}

uint8_t navigator_own_marks(const uint8_t slot) {
    return slot < MULTI_COPY_COUNT ? ownMarks[0][slot] : 0;
}

void set_navigator_own_marks(const uint8_t slot, const uint8_t marks) {
    if (slot < MULTI_COPY_COUNT) {
        ownMarks[0][slot] = marks;
    }
}


// ************** The media

// Descriptors are small numbers, reused as files close: each noted again as it is opened
static constexpr int NOTED_DESCRIPTORS = 128;
static medium_t descriptorMedium[NOTED_DESCRIPTORS] = {};
static uint32_t misreads[MEDIUM_COUNT] = {};

static bool starts_with(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

medium_t medium_of_path(const char *path) {
    return starts_with(path, "/sd/navi/test/") || starts_with(path, "/flash/navi/test/") ? MEDIUM_TEST :
           starts_with(path, "/sd/") ? MEDIUM_CARD :
           starts_with(path, "/flash/") ? MEDIUM_FLASH : MEDIUM_OTHER;
}

int open_file(const char *path, const int flags, const int mode) {
    const int fd = open(path, flags, mode);

    if (fd >= 0 && fd < NOTED_DESCRIPTORS) {
        descriptorMedium[fd] = medium_of_path(path);
    }

    return fd;
}

medium_t medium_of_descriptor(const int fd) {
    return fd >= 0 && fd < NOTED_DESCRIPTORS ? descriptorMedium[fd] : MEDIUM_OTHER;
}

void count_misread(const int fd) {
    const medium_t medium = medium_of_descriptor(fd);
    misreads[medium]++;
    LOG_STATUS("Misread on medium %u, %lu there now", (unsigned) medium, (unsigned long) misreads[medium]);
}

uint32_t medium_misreads(const medium_t medium) {
    return misreads[medium];
}

void set_medium_misreads(const medium_t medium, const uint32_t count) {
    misreads[medium] = count;
}

bool file_exists(const char *path) {
    const int fileDescriptor = open_file(path, O_RDONLY);

    if (fileDescriptor < 0) {
        return false;
    }

    close(fileDescriptor);
    return true;
}

static bool wrap_same(const int a, const int b) {
    static uint8_t bufferA[256];
    static uint8_t bufferB[256];

    while (true) {
        const ssize_t readA = read(a, bufferA, sizeof(bufferA));
        const ssize_t readB = read(b, bufferB, sizeof(bufferB));

        if (readA != readB || readA < 0) {
            return false;
        }

        if (readA == 0) {
            return true;
        }

        if (memcmp(bufferA, bufferB, readA) != 0) {
            return false;
        }
    }
}

bool same_bytes(const char *pathA, const char *pathB) {
    const int a = open_file(pathA, O_RDONLY);
    const int b = a >= 0 ? open_file(pathB, O_RDONLY) : -1;
    const bool same = b >= 0 && wrap_same(a, b);

    if (a >= 0) {
        close(a);
    }

    if (b >= 0) {
        close(b);
    }

    return same;
}

static bool wrap_copy(const int from, const int to) {
    static uint8_t buffer[1024];
    ssize_t readBytes = 0;
    bool written = true;

    while (written && (readBytes = read(from, buffer, sizeof(buffer))) > 0) {
        written = write(to, buffer, readBytes) == readBytes;
    }

    return written && readBytes == 0 && fsync(to) == 0;
}

bool copy_whole_file(const char *fromPath, const char *toPath) {
    if (file_exists(toPath)) {
        unlink(toPath);
    }

    const int from = open_file(fromPath, O_RDONLY);
    const int to = from >= 0 ? open_file(toPath, O_RDWR | O_CREAT | O_EXCL, 0666) : -1;
    const bool copied = to >= 0 && wrap_copy(from, to);

    if (from >= 0) {
        close(from);
    }

    if (to >= 0) {
        close(to);
    }

    return copied;
}

bool data_copy_reachable(const uint8_t copy) {
    return copy >= DATA_SET_SD_COPIES ? flashMounted : cardMounted;
}


// ************** The device's own files

// The card files whose flash copies are kept apart this session
static constexpr uint8_t MOST_APART = 8;
static char apart[MOST_APART][DATA_PATH_LENGTH] = {};
static uint8_t apartCount = 0;

bool flash_copy_kept_apart(const char *cardPath) {
    bool found = false;

    for (uint8_t n = 0; n < apartCount; n++) {
        found = found || strcmp(apart[n], cardPath) == 0;
    }

    return found;
}

void keep_flash_copy_apart(const char *cardPath) {
    if (flash_copy_kept_apart(cardPath) || apartCount == MOST_APART) {
        return;
    }

    strncpy(apart[apartCount], cardPath, DATA_PATH_LENGTH - 1);
    apartCount++;
}

void bring_flash_copies_back() {
    apartCount = 0;
}

bool flash_path_of(const char *cardPath, char *path, const size_t size) {
    if (strncmp(cardPath, "/sd/", 4) != 0) {
        LOG_ERROR("ER0138", "%s is not on the card: no flash copy", cardPath);
        return false;
    }

    const int length = snprintf(path, size, "/flash/%s", cardPath + 4);
    return length >= 0 && (size_t) length < size;
}

// One copy read-write: opened if it is there, else made if create is given. -1 if neither
static int open_one(const char *path, const bool create) {
    const bool present = file_exists(path);

    if (present) {
        return open_file(path, O_RDWR);
    }

    return create ? open_file(path, O_RDWR | O_CREAT | O_EXCL, 0666) : -1;
}

bool kept_on_both_media(const uint8_t fileType) {
    return file_storage(fileType) == STORAGE_HIGH_LOSS;
}

own_file_t open_own_file(const char *cardPath, const uint8_t fileType, const bool create) {
    char flashPath[DATA_PATH_LENGTH];
    own_file_t file;

    // With the card, the flash only for a file kept on both media, and not while its flash copy waits for a choice
    const bool flashNamed = flash_path_of(cardPath, flashPath, sizeof(flashPath));
    const bool flashUsed = flashNamed &&
                           (!cardMounted || (kept_on_both_media(fileType) && !flash_copy_kept_apart(cardPath)));
    const int card = cardMounted ? open_one(cardPath, create) : -1;
    const int flash = flashUsed ? open_one(flashPath, create) : -1;

    if (cardMounted && card < 0 && (create || file_exists(cardPath))) {
        LOG_ERROR("ER0139", "%s could not be opened, the flash copy used alone", cardPath);
    }

    file.primary = card >= 0 ? card : flash;
    file.mirror = card >= 0 ? flash : -1;

    return file;
}

void close_own_file(own_file_t &file) {
    if (file.primary >= 0) {
        close(file.primary);
    }

    if (file.mirror >= 0) {
        close(file.mirror);
    }

    file = own_file_t();
}

bool own_file_exists(const char *cardPath) {
    char flashPath[DATA_PATH_LENGTH];
    const bool onCard = cardMounted && file_exists(cardPath);
    const bool flashUsed = !(cardMounted && flash_copy_kept_apart(cardPath));
    const bool inFlash = flashUsed && flash_path_of(cardPath, flashPath, sizeof(flashPath)) && file_exists(flashPath);

    return onCard || inFlash;
}

bool file_of_type(const char *path, const uint8_t fileType) {
    uint8_t first = 0;
    const int fd = open_file(path, O_RDONLY);
    const bool read = fd >= 0 && ::read(fd, &first, 1) == 1;

    if (fd >= 0) {
        close(fd);
    }

    return read && first == fileType;
}

bool own_file_of_type(const char *cardPath, const uint8_t fileType) {
    char flashPath[DATA_PATH_LENGTH];
    const bool onCard = cardMounted && file_of_type(cardPath, fileType);
    const bool flashUsed = !(cardMounted && flash_copy_kept_apart(cardPath));
    const bool inFlash = flashUsed && flash_path_of(cardPath, flashPath, sizeof(flashPath)) &&
                         file_of_type(flashPath, fileType);

    return onCard || inFlash;
}

bool restart_own_file(own_file_t &file, const char *cardPath, const uint8_t fileType) {
    close_own_file(file);
    unlink_own_file(cardPath);
    file = open_own_file(cardPath, fileType, true);

    return file.primary >= 0;
}

bool unlink_own_file(const char *cardPath) {
    char flashPath[DATA_PATH_LENGTH];

    if (cardMounted && file_exists(cardPath)) {
        unlink(cardPath);
    }

    // A flash copy kept apart waits for the navigator's choice
    const bool flashUsed = !(cardMounted && flash_copy_kept_apart(cardPath));
    const bool flashNamed = flashUsed && flash_path_of(cardPath, flashPath, sizeof(flashPath));

    if (flashNamed && file_exists(flashPath)) {
        unlink(flashPath);
    }

    return !own_file_exists(cardPath);
}


// ************** The result log's places

// The folder of a place, such as "/sd/navi/history/2"
static bool result_log_folder(const uint8_t place, char *path, const size_t size) {
    const char *base = place < RESULT_LOG_CARD_COPIES ? (selfTestFiles ? SELF_TEST_FOLDER : "/sd/navi")
                                                      : (selfTestFiles ? FLASH_SELF_TEST_FOLDER : "/flash/navi");
    const int length = place < RESULT_LOG_CARD_COPIES
                       ? snprintf(path, size, "%s/history/%u", base, (unsigned) place + 1)
                       : snprintf(path, size, "%s/%s", base, place == RESULT_LOG_LAST ? "last" : "history");

    return place < RESULT_LOG_PLACES && length >= 0 && (size_t) length < size;
}

bool result_log_path(const uint8_t place, const char *file, char *path, const size_t size) {
    char history[DATA_PATH_LENGTH];
    const bool folderNamed = result_log_folder(place, path, size);

    // The card's copies are numbered folders in a folder of their own
    const char *slash = folderNamed ? strrchr(path, '/') : nullptr;
    const size_t parentLength = slash != nullptr ? (size_t) (slash - path) : 0;
    const bool parentNamed = place < RESULT_LOG_CARD_COPIES && parentLength < sizeof(history);

    if (parentNamed) {
        memcpy(history, path, parentLength);
        history[parentLength] = 0;
    }

    const bool foldersMade = folderNamed && (!parentNamed || make_folder(history)) && make_folder(path);
    const size_t folderLength = foldersMade ? strlen(path) : 0;
    const int length = foldersMade ? snprintf(path + folderLength, size - folderLength, "/%s", file) : -1;

    if (length < 0 || (size_t) length >= size - folderLength) {
        LOG_ERROR("ER0142", "No path for %s in place %u of the result log", file, (unsigned) place + 1);
        return false;
    }

    return true;
}

bool result_log_reachable(const uint8_t place) {
    return place >= RESULT_LOG_CARD_COPIES || cardMounted;
}

uint8_t result_log_history() {
    return cardMounted ? 0 : RESULT_LOG_FLASH;
}
