#include "own_files_test.h"
#include "file_check.h"
#include <observation_files.h>
#include <ephemeris_files.h>
#include <result_log.h>
#include <self_test.h>
#include <fcntl.h>
#include <string.h>

static const Vector3D TEST_INTERCEPTS[] = {
    { .x = 1, .y = 0, .z = 0 },
    { .x = 0, .y = 1, .z = 0 },
    { .x = 0, .y = 0, .z = 1 },
};

static constexpr uint64_t OTHER_DEVICE = 0x0000CBA987654321ULL;

// A byte in the coefficients of intercept 1, so that its line fails its checksum
static constexpr off_t DAMAGED_INTERCEPT_BYTE = InterceptsHeader::bufferLength + InterceptRecord::bufferLength + 15;

static bool wrap_files_same(const int a, const int b) {
    uint8_t bufferA[64];
    uint8_t bufferB[64];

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

// Whether the card's and the flash's copies of an own file hold the same bytes
static bool copies_same(const char *cardPath) {
    char flashPath[DATA_PATH_LENGTH];
    const bool named = flash_path_of(cardPath, flashPath, sizeof(flashPath));
    const int a = named ? open(cardPath, O_RDONLY) : -1;
    const int b = named ? open(flashPath, O_RDONLY) : -1;
    const bool same = a >= 0 && b >= 0 && wrap_files_same(a, b);

    if (a >= 0) {
        close(a);
    }

    if (b >= 0) {
        close(b);
    }

    return same;
}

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

static bool make_intercepts() {
    uint32_t number = 0;
    bool added = interceptList.create();

    for (const Vector3D &intercept : TEST_INTERCEPTS) {
        added = added && interceptList.addIntercept(0, 1, intercept, true, &number);
    }

    interceptList.end();
    return added;
}

// Intercept 1 as written: read through the list, as the fix reads it
static bool intercept_1_right() {
    Vector3D intercept = {};
    const bool begun = interceptList.begin();
    const bool read = begun && interceptList.getIntercept(1, &intercept);
    interceptList.end();

    return read && intercept.x == TEST_INTERCEPTS[1].x && intercept.y == TEST_INTERCEPTS[1].y &&
           intercept.z == TEST_INTERCEPTS[1].z;
}

// A write to the intercepts in flash-only mode, under a write mark of its own: the flash's copy the newer
static bool write_in_flash_only(const write_mark_t &mark) {
    set_card_mounted(false);
    set_write_mark(mark);

    const bool begun = interceptList.begin();
    const bool written = begun && interceptList.setInUse(0, false);
    interceptList.end();

    set_card_mounted(true);
    return written;
}

static void test_both_media(self_test_t *test, const char *path) {
    check_true(test, "own files: three intercepts written", make_intercepts());
    check_true(test, "own files: the card's and the flash's copies the same", copies_same(path));

    test_note(test, "a line of the card's intercepts damaged on purpose: the ER0106, ER0135 and ER1305 lines are "
              "expected");
    const bool damaged = flip_byte(path, DAMAGED_INTERCEPT_BYTE);
    check_true(test, "own files: a line of the card's copy damaged", damaged);
    check_true(test, "own files: the damaged line read from the flash's copy", intercept_1_right());

    const int bad = check_own_copies();
    check_near(test, "own files: the file check finds the damaged copy", bad, 1, 0, " copies");

    int repaired = 0;
    int failed = 0;
    int lost = 0;
    repair_own_copies(&repaired, &failed, &lost);
    check_near(test, "own files: repaired from the flash's copy", repaired, 1, 0, " copies");
    check_near(test, "own files: no repair failed", failed, 0, 0, " copies");
    check_true(test, "own files: after repair, the copies the same", copies_same(path));
    check_near(test, "own files: checked again, every copy sound", check_own_copies(), 0, 0, " copies");
}

static void test_reconcile(self_test_t *test, const char *path) {
    const write_mark_t mark = current_write_mark();
    const own_file_info_t *info = own_file(FILE_TYPE_INTERCEPTS);

    // Written while the card was away: the flash's copy the newer
    const bool flashNewer = write_in_flash_only({ mark.device, mark.boot + 5 });
    check_true(test, "own files: written in flash-only mode, the card's copy left behind",
               flashNewer && !copies_same(path));
    check_true(test, "own files: the card mounts, the flash's newer copy over the card's",
               info != nullptr && reconcile_own_file(*info, path) == OWN_CARD_REFRESHED);
    check_true(test, "own files: the copies the same again", copies_same(path));
    check_true(test, "own files: the same marks, nothing to copy",
               info != nullptr && reconcile_own_file(*info, path) == OWN_SAME);

    // Written by another device: neither the newer, both kept
    const bool otherWritten = write_in_flash_only({ OTHER_DEVICE, mark.boot + 6 });
    check_true(test, "own files: the flash's copy written by another device",
               otherWritten && info != nullptr && reconcile_own_file(*info, path) == OWN_KEPT_APART);
    check_true(test, "own files: the other device's copy kept, not copied over", !copies_same(path));

    own_file_t file = open_own_file(path, false);
    check_true(test, "own files: the flash's copy kept apart is not written with the card's",
               file.primary >= 0 && file.mirror < 0);
    close_own_file(file);

    bring_flash_copies_back();
    set_write_mark(mark);
}

// Writes a file on the card alone: the flash copy removed first
static bool write_card_only(const char *path, const uint8_t *bytes, const size_t size) {
    unlink_own_file(path);
    const int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0666);
    const bool written = fd >= 0 && write(fd, bytes, size) == (ssize_t) size;

    if (fd >= 0) {
        close(fd);
    }

    return written;
}

static off_t file_length(const char *path) {
    const int fd = open(path, O_RDONLY);
    const off_t length = fd >= 0 ? lseek(fd, 0, SEEK_END) : -1;

    if (fd >= 0) {
        close(fd);
    }

    return length;
}

// An observations file with no usable copy, as one from before a change of layout: on the card only, its header junk
static void test_unrecoverable(self_test_t *test) {
    static const uint8_t JUNK[ObservationsHeader::bufferLength + 3 * ObservationRecord::bufferLength] = { 0x55, 0xAA };
    const char *path = working_path(ASTRO_OBSERVATIONS);
    int repaired = 0;
    int failed = 0;
    int lost = 0;

    check_true(test, "own files: an observations file of junk written on the card",
               write_card_only(path, JUNK, sizeof(JUNK)));

    test_note(test, "an observations file with no usable copy, on purpose: the ER1308 lines are expected");
    check_near(test, "own files: the file check marks the file with no usable copy", check_own_copies(), 1, 0,
               " copies");

    // Started over by its list after the check, before the repair: looked at again, it is not deleted
    const uint32_t count = observationList.getObservationCount();
    check_true(test, "own files: the list starts the file over, empty", count == 0 && own_file_exists(path));
    check_near(test, "own files: started over, nothing of the old file past the header", (double) file_length(path),
               ObservationsHeader::bufferLength, 0, " bytes");
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "own files: written since the check, not deleted by the repair",
               lost == 0 && failed == 0 && own_file_exists(path));

    // Left as it is: deleted, counted as lost, not as repaired
    write_card_only(path, JUNK, sizeof(JUNK));
    check_near(test, "own files: junk again, marked again", check_own_copies(), 1, 0, " copies");
    repaired = 0;
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "own files: the file with no usable copy deleted, counted as lost",
               lost == 1 && repaired == 0 && failed == 0 && !own_file_exists(path));
    check_near(test, "own files: checked again, nothing marked", check_own_copies(), 0, 0, " copies");
}

// Flips a byte of the header's line count in both copies, the file type left: a damaged header, not another layout
static bool damage_both_headers(const char *path) {
    char flashPath[DATA_PATH_LENGTH];
    const bool named = flash_path_of(path, flashPath, sizeof(flashPath));

    return named && flip_byte(path, 2) && flip_byte(flashPath, 2);
}

static bool result_files_gone() {
    return !own_file_exists(working_path(ASTRO_RESULTS)) && !own_file_exists(working_path(ASTRO_RESULT_OBSERVATIONS)) &&
           !own_file_exists(working_path(ASTRO_RESULT_INTERCEPTS));
}

// The result log: started over only as a whole, and only for another layout; a damaged header is left to the repair
static void test_result_log_starts_over(self_test_t *test) {
    static const uint8_t OLD[ArchiveHeader::bufferLength + 2 * ResultRecord::bufferLength] = { 15, 0xAA };
    static ArchiveFile<ResultRecord> results = ArchiveFile<ResultRecord>(ASTRO_RESULTS, FILE_TYPE_RESULTS);
    const char *path = working_path(ASTRO_RESULTS);
    int repaired = 0;
    int failed = 0;
    int lost = 0;

    // A results file of a retired type: the three files start over together, nothing left past the headers
    const bool begun = resultLog.begin();
    resultLog.end();
    const bool written = begun && write_card_only(path, OLD, sizeof(OLD));
    check_true(test, "own files: a results file of a retired type", written && results.toStartOver());
    test_note(test, "a results file of a retired type, on purpose: the result log starts over");
    const bool begunAgain = resultLog.begin();
    const uint32_t count = resultLog.results.getCount();
    resultLog.end();
    check_true(test, "own files: the result log started over, empty", begunAgain && count == 0);
    check_near(test, "own files: started over, nothing of the old file past the header", (double) file_length(path),
               ArchiveHeader::bufferLength, 0, " bytes");

    // A header damaged in both copies, its type intact: not started over, refused and left to the file check
    const bool damaged = damage_both_headers(path);
    test_note(test, "a results header damaged on purpose: the ER0106, ER0377 and ER1308 lines are expected");
    check_true(test, "own files: a damaged results header, not to start over", damaged && !results.toStartOver());
    check_true(test, "own files: a damaged results header, refused", !results.open(false));
    results.close();

    // The file check marks it lost; the repair deletes the three files together
    check_near(test, "own files: the damaged results file marked", check_own_copies(), 1, 0, " copies");
    repair_own_copies(&repaired, &failed, &lost);
    check_true(test, "own files: the result log's three files deleted together, counted as lost",
               lost == 3 && failed == 0 && result_files_gone());
}

static void test_flash_only(self_test_t *test) {
    const copy_health_t cardBefore = copy_health(FILE_TYPE_STAR_CATALOGUE, 0);

    set_card_mounted(false);
    const file_string name = starNames.getName(STAR(0));
    const file_check_counts_t counts = check_data_files();
    set_card_mounted(true);

    const copy_health_t &cardAfter = copy_health(FILE_TYPE_STAR_CATALOGUE, 0);
    check_true(test, "flash-only mode: a star read by its name, from the flash's copy", strcmp(name.buffer, "?") != 0);
    check_true(test, "flash-only mode: the card's copy not tried, not marked",
               cardAfter.firstReadsFailed == cardBefore.firstReadsFailed && cardAfter.damaged == cardBefore.damaged);
    check_near(test, "flash-only mode: the file check finds no copy bad, the card's not looked at", counts.copiesBad,
               0, 0, " copies");
}

// The self test's own files, on both media, left by earlier runs: the file check counts every bad copy
static bool clear_test_own_files() {
    const bool observations = observationList.clear();
    const bool intercepts = interceptList.clear();
    const bool fixes = fixList.clear();
    const bool results = unlink_own_file(working_path(ASTRO_RESULTS)) &&
                         unlink_own_file(working_path(ASTRO_RESULT_OBSERVATIONS)) &&
                         unlink_own_file(working_path(ASTRO_RESULT_INTERCEPTS));

    return observations && intercepts && fixes && results;
}

void test_own_files(self_test_t *test) {
    const bool folderMade = use_self_test_files(true);

    if (!check_true(test, "own files: the self test's folders on the card and in the flash", folderMade)) {
        use_self_test_files(false);
        return;
    }

    check_true(test, "own files: the self test's own files from earlier runs removed", clear_test_own_files());

    const char *path = working_path(ASTRO_INTERCEPTS);
    test_both_media(test, path);
    test_reconcile(test, path);
    interceptList.clear();
    test_unrecoverable(test);
    test_result_log_starts_over(test);
    use_self_test_files(false);

    test_flash_only(test);
}
