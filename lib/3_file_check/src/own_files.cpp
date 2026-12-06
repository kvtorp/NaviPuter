//
// The device's own files on the card and in the flash (info/file-hardening.md): the two copies reconciled by their
// write marks when the card mounts, checked, and repaired record by record from each other. The copies of one file
// share their layout and every record's place, so a record is read from one, its checksum checked, and saved at the
// same place in the other.
//

#include "file_check.h"
#include <persistence.h>
#include <observation_files.h>
#include <result_log.h>
#include <logging.h>
#include <fcntl.h>
#include <string.h>

// The device's own files: their paths in the navigator's set and the self test's, and their header and record sizes
static const own_file_info_t OWN_FILES[] = {
    { "Persistence", FILE_TYPE_PERSISTENCE, { PERSISTENCE_FILE, PERSISTENCE_FILE },
      PersistenceHeader::bufferLength, PersistenceRecord::bufferLength },
    { "Observations", FILE_TYPE_OBSERVATIONS, ASTRO_OBSERVATIONS,
      ObservationsHeader::bufferLength, ObservationRecord::bufferLength },
    { "Intercepts", FILE_TYPE_INTERCEPTS, ASTRO_INTERCEPTS,
      InterceptsHeader::bufferLength, InterceptRecord::bufferLength },
    { "Fixes", FILE_TYPE_FIXES, ASTRO_FIXES, FixesHeader::bufferLength, FixRecord::bufferLength },
    { "Results", FILE_TYPE_RESULTS, ASTRO_RESULTS, ArchiveHeader::bufferLength, ResultRecord::bufferLength },
    { "Result observations", FILE_TYPE_RESULT_OBSERVATIONS, ASTRO_RESULT_OBSERVATIONS,
      ArchiveHeader::bufferLength, ResultObservationRecord::bufferLength },
    { "Result intercepts", FILE_TYPE_RESULT_INTERCEPTS, ASTRO_RESULT_INTERCEPTS,
      ArchiveHeader::bufferLength, ResultInterceptRecord::bufferLength },
};

static constexpr size_t OWN_FILE_COUNT = sizeof(OWN_FILES) / sizeof(OWN_FILES[0]);

// The largest header or record of an own file: the buffer they are read into, kept off the stack. An observation line
// holds a whole observation
static constexpr size_t larger(const size_t a, const size_t b) {
    return a > b ? a : b;
}

static constexpr size_t LARGEST_LINE =
    larger(larger(larger(PersistenceRecord::bufferLength, ObservationRecord::bufferLength),
                  larger(InterceptRecord::bufferLength, FixRecord::bufferLength)),
           larger(larger(ResultRecord::bufferLength, ResultObservationRecord::bufferLength),
                  larger(ResultInterceptRecord::bufferLength, larger(PersistenceHeader::bufferLength,
                                                                     ArchiveHeader::bufferLength))));

static uint8_t lineBuffer[LARGEST_LINE];

// The copies found damaged by the last check, by own file: the card's, and the flash's
static bool ownDamaged[OWN_FILE_COUNT][2] = {};

// The own files the last check found with no usable copy at all, to be deleted by the file repair
static bool ownLost[OWN_FILE_COUNT] = {};
static constexpr uint8_t CARD = 0;
static constexpr uint8_t FLASH = 1;

const own_file_info_t *own_file(const uint8_t fileType) {
    const own_file_info_t *found = nullptr;

    for (const own_file_info_t &info : OWN_FILES) {
        found = info.fileType == fileType ? &info : found;
    }

    return found;
}


// ************** One copy, raw

typedef struct own_copy_t {
    bool present;
    bool headerSound;       // Sound, and of the file's type
    write_mark_t mark;
    uint32_t lines;         // Whole lines after the header, by the length
} own_copy_t;

static bool read_raw(const int fd, const off_t position, uint8_t *bytes, const size_t size) {
    const bool found = lseek(fd, position, SEEK_SET) == position;

    return found && read(fd, bytes, size) == (ssize_t) size;
}

static bool write_raw(const int fd, const off_t position, const uint8_t *bytes, const size_t size) {
    const bool found = lseek(fd, position, SEEK_SET) == position;

    return found && write(fd, bytes, size) == (ssize_t) size;
}

static bool raw_sound(const uint8_t *bytes, const size_t size) {
    UbxChecksum checksum;
    checksum.reset();
    checksum.update(bytes, size - 2);

    return checksum.check(bytes[size - 2], bytes[size - 1]);
}

// The mark in the ten bytes before the header's checksum (MarkedHeader, records.h)
static write_mark_t raw_mark(const uint8_t *header, const size_t size) {
    uint16_t high = 0;
    uint32_t low = 0;
    write_mark_t mark;

    memcpy(&high, header + size - 12, sizeof(high));
    memcpy(&low, header + size - 10, sizeof(low));
    memcpy(&mark.boot, header + size - 6, sizeof(mark.boot));
    mark.device = ((uint64_t) high << 32) | low;

    return mark;
}

static own_copy_t examine(const char *path, const own_file_info_t &info) {
    uint8_t *header = lineBuffer;
    own_copy_t copy = {};

    const int fd = open(path, O_RDONLY);

    if (fd < 0) {
        return copy;
    }

    copy.present = true;
    const off_t length = lseek(fd, 0, SEEK_END);
    const bool headerRead = length >= (off_t) info.headerSize && read_raw(fd, 0, header, info.headerSize);
    close(fd);

    copy.headerSound = headerRead && raw_sound(header, info.headerSize) && header[0] == info.fileType;
    copy.mark = copy.headerSound ? raw_mark(header, info.headerSize) : write_mark_t();
    copy.lines = length > (off_t) info.headerSize ? (uint32_t) ((length - info.headerSize) / info.recordSize) : 0;

    return copy;
}


// ************** Reconciling

/*
 * Copies one copy over the other, the newer over the older: every line whose checksum checks, at its place, the header
 * last, so that a copy cut off on the way keeps its old mark and is copied again at the next startup
 */
static bool wrap_copy_own(const int from, const int to, const own_file_info_t &info, const uint32_t lines) {
    uint8_t *bytes = lineBuffer;
    uint32_t unsound = 0;

    for (uint32_t line = 0; line < lines; line++) {
        const off_t position = (off_t) (info.headerSize + line * info.recordSize);
        const bool sound = read_raw(from, position, bytes, info.recordSize) && raw_sound(bytes, info.recordSize);
        const bool written = sound && write_raw(to, position, bytes, info.recordSize);

        unsound += written ? 0 : 1;
    }

    const bool headerRead = read_raw(from, 0, bytes, info.headerSize) && raw_sound(bytes, info.headerSize);
    const bool headerWritten = headerRead && fsync(to) == 0 && write_raw(to, 0, bytes, info.headerSize) &&
                               fsync(to) == 0;

    if (unsound > 0) {
        LOG_ERROR("ER1301", "%s: %lu lines not sound or not written in the copy", info.label, (unsigned long) unsound);
    }

    return headerWritten && unsound == 0;
}

static bool copy_own(const char *fromPath, const char *toPath, const own_file_info_t &info, const uint32_t lines) {
    const int from = open(fromPath, O_RDONLY);

    if (from < 0) {
        LOG_ERROR("ER1302", "%s: %s could not be opened to copy from", info.label, fromPath);
        return false;
    }

    if (file_exists(toPath)) {
        unlink(toPath);
    }

    const int to = open(toPath, O_RDWR | O_CREAT | O_EXCL, 0666);

    if (to < 0) {
        close(from);
        LOG_ERROR("ER1303", "%s: %s could not be made to copy into", info.label, toPath);
        return false;
    }

    const bool copied = wrap_copy_own(from, to, info, lines);
    close(to);
    close(from);

    return copied;
}

own_reconcile_t reconcile_own_file(const own_file_info_t &info, const char *cardPath) {
    char flashPath[DATA_PATH_LENGTH];

    if (!card_mounted() || !flash_path_of(cardPath, flashPath, sizeof(flashPath))) {
        return OWN_NOTHING;
    }

    const own_copy_t card = examine(cardPath, info);
    const own_copy_t flash = examine(flashPath, info);

    if (!card.headerSound && !flash.headerSound) {
        return OWN_NOTHING;
    }

    // Written by another device: neither is the newer. Both kept, until the navigator chooses
    if (card.headerSound && flash.headerSound && card.mark.device != flash.mark.device) {
        LOG_ERROR("ER1304", "%s: the card's copy was written by device %012llx, the flash's by %012llx; the flash's "
                  "kept apart until the navigator chooses", info.label, (unsigned long long) card.mark.device,
                  (unsigned long long) flash.mark.device);
        keep_flash_copy_apart(cardPath);
        return OWN_KEPT_APART;
    }

    const bool flashNewer = flash.headerSound && (!card.headerSound || flash.mark.boot > card.mark.boot);
    const bool cardNewer = card.headerSound && (!flash.headerSound || card.mark.boot > flash.mark.boot);

    if (flashNewer) {
        LOG_STATUS("%s: the flash's copy is the newer, boot %lu; the card's refreshed from it", info.label,
                   (unsigned long) flash.mark.boot);
        return copy_own(flashPath, cardPath, info, flash.lines) ? OWN_CARD_REFRESHED : OWN_FAILED;
    }

    if (cardNewer) {
        LOG_STATUS("%s: the card's copy is the newer, boot %lu; the flash's refreshed from it", info.label,
                   (unsigned long) card.mark.boot);
        return copy_own(cardPath, flashPath, info, card.lines) ? OWN_FLASH_REFRESHED : OWN_FAILED;
    }

    return OWN_SAME;
}

void reconcile_own_files() {
    if (!card_mounted()) {
        LOG_STATUS("Own files: flash-only mode, nothing to reconcile");
        return;
    }

    for (const own_file_info_t &info : OWN_FILES) {
        reconcile_own_file(info, working_path(info.paths));
    }
}


// ************** Checking and repairing

// Every line of a copy sound, and its header: false if any is not, or the copy is missing
static bool copy_sound(const char *path, const own_file_info_t &info) {
    uint8_t *bytes = lineBuffer;
    const own_copy_t copy = examine(path, info);
    const int fd = copy.headerSound ? open(path, O_RDONLY) : -1;

    if (fd < 0) {
        return false;
    }

    uint32_t unsound = 0;

    for (uint32_t line = 0; line < copy.lines; line++) {
        const off_t position = (off_t) (info.headerSize + line * info.recordSize);
        const bool sound = read_raw(fd, position, bytes, info.recordSize) && raw_sound(bytes, info.recordSize);
        unsound += sound ? 0 : 1;
    }

    close(fd);
    return unsound == 0;
}

int check_own_copies() {
    char flashPath[DATA_PATH_LENGTH];
    int bad = 0;

    for (size_t n = 0; n < OWN_FILE_COUNT; n++) {
        const own_file_info_t &info = OWN_FILES[n];
        const char *cardPath = working_path(info.paths);
        const bool flashNamed = flash_path_of(cardPath, flashPath, sizeof(flashPath));

        // A file the device has not written yet has no copies to check
        const bool onCard = card_mounted() && file_exists(cardPath);
        const bool inFlash = flashNamed && file_exists(flashPath);

        ownLost[n] = false;
        ownDamaged[n][CARD] = false;
        ownDamaged[n][FLASH] = false;

        if (!onCard && !inFlash) {
            continue;
        }

        // Neither copy with a sound header of this type, as a file from before a change of layout: nothing to repair
        // from, so the file repair deletes it, and it starts over when next written. Only with both copies looked at,
        // and not persistence, open for the device's life: its startup starts such a file over
        const bool cardUsable = onCard && examine(cardPath, info).headerSound;
        const bool flashUsable = inFlash && examine(flashPath, info).headerSound;
        const bool repairable = cardUsable || flashUsable;
        const bool bothLookedAt = card_mounted() && !flash_copy_kept_apart(cardPath);
        ownLost[n] = !repairable && bothLookedAt && info.fileType != FILE_TYPE_PERSISTENCE;

        if (ownLost[n]) {
            LOG_ERROR("ER1308", "%s: no copy usable, to be deleted by the file repair, %s", info.label, cardPath);
        }

        // A copy missing where the other is there is damaged; in flash-only mode the card's is not looked at, and a
        // flash copy kept apart, of another device, waits for the navigator's choice
        ownDamaged[n][CARD] = repairable && card_mounted() && !copy_sound(cardPath, info);
        ownDamaged[n][FLASH] = repairable && !flash_copy_kept_apart(cardPath) && !copy_sound(flashPath, info);

        if (ownDamaged[n][CARD]) {
            LOG_ERROR("ER1305", "%s: the card's copy not sound, %s", info.label, cardPath);
        }

        if (ownDamaged[n][FLASH]) {
            LOG_ERROR("ER1306", "%s: the flash's copy not sound, %s", info.label, flashPath);
        }

        bad += (ownDamaged[n][CARD] ? 1 : 0) + (ownDamaged[n][FLASH] ? 1 : 0) + (ownLost[n] ? 1 : 0);
    }

    return bad;
}

bool own_copies_marked() {
    bool marked = false;

    for (size_t n = 0; n < OWN_FILE_COUNT; n++) {
        marked = marked || ownDamaged[n][CARD] || ownDamaged[n][FLASH] || ownLost[n];
    }

    return marked;
}

/*
 * The damaged copy repaired from the other: its header, if not sound, and every line not sound in it or missing, from
 * the other where it is sound there. True if afterwards the copy is sound
 */
static bool wrap_repair_own(const int damaged, const int good, const own_file_info_t &info, const uint32_t lines) {
    uint8_t *bytes = lineBuffer;
    uint32_t failed = 0;

    for (uint32_t line = 0; line < lines; line++) {
        const off_t position = (off_t) (info.headerSize + line * info.recordSize);
        const bool soundHere = read_raw(damaged, position, bytes, info.recordSize) &&
                               raw_sound(bytes, info.recordSize);

        if (soundHere) {
            continue;
        }

        const bool soundThere = read_raw(good, position, bytes, info.recordSize) && raw_sound(bytes, info.recordSize);
        const bool written = soundThere && write_raw(damaged, position, bytes, info.recordSize);
        failed += written ? 0 : 1;
    }

    const bool headerHere = read_raw(damaged, 0, bytes, info.headerSize) && raw_sound(bytes, info.headerSize);
    const bool headerThere = !headerHere && read_raw(good, 0, bytes, info.headerSize) &&
                             raw_sound(bytes, info.headerSize);
    const bool headerWritten = headerHere || (headerThere && write_raw(damaged, 0, bytes, info.headerSize));
    const bool synced = fsync(damaged) == 0;

    return failed == 0 && headerWritten && synced;
}

static bool repair_own_copy(const char *damagedPath, const char *goodPath, const own_file_info_t &info) {
    const own_copy_t good = examine(goodPath, info);
    const own_copy_t damagedCopy = examine(damagedPath, info);

    if (!good.headerSound) {
        LOG_ERROR("ER1307", "%s: no sound copy to repair %s from", info.label, damagedPath);
        return false;
    }

    // A copy missing, or of another device, is not mended line by line: made afresh from the other
    if (!damagedCopy.present) {
        return copy_own(goodPath, damagedPath, info, good.lines);
    }

    const int damaged = open(damagedPath, O_RDWR);
    const int other = open(goodPath, O_RDONLY);
    const uint32_t lines = good.lines > damagedCopy.lines ? good.lines : damagedCopy.lines;
    const bool repaired = damaged >= 0 && other >= 0 && wrap_repair_own(damaged, other, info, lines);

    if (damaged >= 0) {
        close(damaged);
    }

    if (other >= 0) {
        close(other);
    }

    return repaired && copy_sound(damagedPath, info);
}

// The three files of the result log: a result holds its place in the other two, so they are deleted together
static bool in_result_log(const own_file_info_t &info) {
    return info.fileType == FILE_TYPE_RESULTS || info.fileType == FILE_TYPE_RESULT_OBSERVATIONS ||
           info.fileType == FILE_TYPE_RESULT_INTERCEPTS;
}

// Whether a copy's header is usable, read twice: a read that fails once, the commonest fault of a card, is no reason
static bool header_usable(const char *path, const own_file_info_t &info) {
    return examine(path, info).headerSound || examine(path, info).headerSound;
}

/*
 * Still no usable copy, looked at again just before deleting: the check may have met a passing read error, or the file
 * may have been started over and written since
 */
static bool still_lost(const own_file_info_t &info) {
    char flashPath[DATA_PATH_LENGTH];
    const char *cardPath = working_path(info.paths);
    const bool flashNamed = flash_path_of(cardPath, flashPath, sizeof(flashPath));

    return !header_usable(cardPath, info) && !(flashNamed && header_usable(flashPath, info));
}

/*
 * The files marked with no usable copy, if they still have none, deleted, each to start over when next written; the
 * result log's three files together. Counted into startedOver and failed
 */
static void delete_lost_files(int *startedOver, int *failed) {
    bool confirmed[OWN_FILE_COUNT] = {};
    bool resultLogLost = false;

    for (size_t n = 0; n < OWN_FILE_COUNT; n++) {
        confirmed[n] = ownLost[n] && card_mounted() && still_lost(OWN_FILES[n]);
        resultLogLost = resultLogLost || (confirmed[n] && in_result_log(OWN_FILES[n]));

        if (ownLost[n] && !confirmed[n]) {
            LOG_STATUS("%s: a copy usable when looked at again, not deleted", OWN_FILES[n].label);
        }

        ownLost[n] = false;
    }

    for (size_t n = 0; n < OWN_FILE_COUNT; n++) {
        const own_file_info_t &info = OWN_FILES[n];
        const char *cardPath = working_path(info.paths);
        const bool toDelete = confirmed[n] || (resultLogLost && in_result_log(info) && own_file_exists(cardPath));

        if (!toDelete) {
            continue;
        }

        const bool deleted = unlink_own_file(cardPath);

        if (!deleted) {
            LOG_ERROR("ER1309", "%s: could not be deleted, %s", info.label, cardPath);
        }

        // Its copies were deleted, or are still marked by the next check
        ownDamaged[n][CARD] = false;
        ownDamaged[n][FLASH] = false;
        *startedOver += deleted ? 1 : 0;
        *failed += deleted ? 0 : 1;
    }
}

void repair_own_copies(int *repaired, int *failed, int *startedOver) {
    char flashPath[DATA_PATH_LENGTH];

    delete_lost_files(startedOver, failed);

    for (size_t n = 0; n < OWN_FILE_COUNT; n++) {
        const own_file_info_t &info = OWN_FILES[n];
        const char *cardPath = working_path(info.paths);
        const bool flashNamed = flash_path_of(cardPath, flashPath, sizeof(flashPath));

        // In flash-only mode the flash's copy has no other to be repaired from, and the card's waits for the card. A
        // flash copy kept apart, of another device, waits for the navigator's choice
        const bool together = card_mounted() && flashNamed && !flash_copy_kept_apart(cardPath);
        const bool cardToRepair = ownDamaged[n][CARD] && together;
        const bool flashToRepair = ownDamaged[n][FLASH] && together;

        if (cardToRepair) {
            const bool done = repair_own_copy(cardPath, flashPath, info);
            ownDamaged[n][CARD] = !done;
            *repaired += done ? 1 : 0;
            *failed += done ? 0 : 1;
        }

        if (flashToRepair) {
            const bool done = repair_own_copy(flashPath, cardPath, info);
            ownDamaged[n][FLASH] = !done;
            *repaired += done ? 1 : 0;
            *failed += done ? 0 : 1;
        }
    }
}
