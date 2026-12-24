//
// The data files NaviMeris makes, in all their copies: a file that reads each record from the first copy holding it
// sound, and repairs a damaged copy from the others (file hardening, info/file-hardening.md). Where the copies are is
// in records.h, data_copy_path. The copies of a file form one whole; the file classes built on DataFile choose among
// them, so what reads their content never has to know there are copies.
//

#ifndef NAVIPUTER_DATA_FILES_H
#define NAVIPUTER_DATA_FILES_H
#include <records.h>
#include <fcntl.h>

// Returned by a locate function when the copy does not cover the record asked for, such as a date outside its span
constexpr uint32_t NOT_IN_COPY = UINT32_MAX;

/*
 * One data file, in all its copies. H is the header's class. A copy is opened only when it checks out: its header
 * sound, its file type, and its length what its header says, so a torn or truncated copy is caught before any record
 * is read. A header that is not sound is taken from a header copy of the copy's set, where it has one, and must then
 * fit the length as well. A copy that does not check out is passed over until the copies in use change
 * (use_test_data_copies), or it is repaired. Whatever is found wrong marks the copy damaged (file_copy_health).
 */
template<typename H>
class DataFile {
public:
    typedef uint32_t (*record_count_t)(const H &header);

    /*
     * For repair, translate: the index in a source copy of the record at index in the target copy, each by its header,
     * or NOT_IN_COPY when the source does not hold it. The same record is the same body and day, or star and year,
     * wherever the copy's span begins. Called as uint32_t translate(const H &target, uint32_t index, const H &source),
     * with the source the copy open, so that it may look in it (readOpenCopy).
     */

    // name: the file's name in every copy. recordCount: how many records a header says its file holds
    DataFile(const char *name, const uint8_t fileType, const size_t recordSize, const record_count_t recordCount)
        : name(name), fileType(fileType), slot(data_file_slot_named(fileType, name)), recordSize(recordSize),
          recordCount(recordCount), copies(data_file_copies(fileType)) { }

    /*
     * Reads a record from the first copy holding it sound, the open copy first. locate gives the record's index in a
     * copy, from that copy's header, or NOT_IN_COPY when the copy does not cover it. A record that fails is read again
     * from the same copy before the next copy is tried: the commonest error of a card, bytes out of order, is gone on
     * the next read. Returns Synced when read, OutOfBounds when no copy covers it, and Corrupt when no copy that covers
     * it holds it sound. The copy it came from stays open; close() closes it.
     */
    template<typename R, typename L>
    RecordState read(R &record, L locate) {
        bool covered = false;
        const int first = openCopy;

        for (int attempt = -1; attempt < copies; attempt++) {
            // The open copy first, then the copies in order
            const int copy = attempt < 0 ? first : attempt;

            if (copy < 0 || (attempt >= 0 && copy == first)) {
                continue;
            }

            const bool opened = open(copy);
            if (!opened) {
                continue;
            }

            const uint32_t index = locate(header);
            if (index == NOT_IN_COPY) {
                continue;
            }

            covered = true;
            record.setFileDescriptor(fileDescriptor);
            record.reset();
            record.readAt(index);

            if (record.getState() == RecordState::Synced) {
                return RecordState::Synced;
            }

            copy_health_t &health = file_copy_health(slot, copy);
            health.firstReadsFailed++;
            LOG_ERROR("ER1110", "%s: record %lu of copy %d is not sound, reading it again", name,
                      (unsigned long) index, copy + 1);

            const bool reopened = reopen(copy);
            if (!reopened) {
                continue;
            }

            record.setFileDescriptor(fileDescriptor);
            record.reset();
            record.readAt(index);

            if (record.getState() == RecordState::Synced) {
                LOG_STATUS("%s: record %lu of copy %d sound when read again", name, (unsigned long) index, copy + 1);
                return RecordState::Synced;
            }

            health.readsAgainFailed++;
            health.damaged = true;
            LOG_ERROR("ER1101", "%s: record %lu of copy %d is not sound, read again either", name,
                      (unsigned long) index, copy + 1);
        }

        return covered ? RecordState::Corrupt : RecordState::OutOfBounds;
    }

    // Opens the first copy that checks out, unless one is open. False if none does
    bool openAny() {
        if (isOpen()) {
            return true;
        }

        for (uint8_t copy = 0; copy < copies; copy++) {
            const bool opened = open(copy);

            if (opened) {
                return true;
            }
        }

        LOG_ERROR("ER1102", "%s: no copy can be read", name);
        return false;
    }

    // Opens a copy and checks it, closing the one open. True if it checks out, and stays open
    bool open(const uint8_t copy) {
        forgetIfCopiesChanged();

        if (copy == openCopy) {
            return true;
        }

        close();

        // In flash-only mode the card's copies are not there to try: passed over, not reported, not marked
        if (copy >= copies || (refused & (1u << copy)) != 0 || !data_copy_reachable(copy)) {
            return false;
        }

        char path[DATA_PATH_LENGTH];
        const bool pathMade = data_copy_path(copy, name, path, sizeof(path));
        fileDescriptor = pathMade ? open_file(path, O_RDONLY) : -1;

        if (fileDescriptor < 0) {
            LOG_ERROR("ER1103", "%s: copy %u is missing, %s", name, (unsigned) copy + 1, path);
            refuse(copy);
            return false;
        }

        const bool checked = wrapCheck(copy, path);

        if (!checked) {
            ::close(fileDescriptor);
            fileDescriptor = -1;
            refuse(copy);
            return false;
        }

        openCopy = copy;
        openHeader = header;
        return true;
    }

    void close() {
        if (fileDescriptor >= 0) {
            ::close(fileDescriptor);
        }

        fileDescriptor = -1;
        openCopy = -1;
    }

    bool isOpen() const {
        return openCopy >= 0;
    }

    // The copy open, -1 for none
    int copyOpen() const {
        return openCopy;
    }

    // Reads a record of the copy open, for finding a place in it: true if sound. Read once, from no other copy
    template<typename R>
    bool readOpenCopy(R &record, const uint32_t index) {
        record.setFileDescriptor(fileDescriptor);
        record.reset();
        record.readAt(index);

        return record.getState() == RecordState::Synced;
    }

    /*
     * Repairs a copy from the others: its header from its own, another copy of its set, or a header copy, whichever
     * is first sound, or, on an empty flash, the set's it is built from where it is the same (data_header_from_source);
     * then every record not sound in it, read from another copy where it is sound, given its place in
     * this copy (record.placeAt, law 3), and saved. A copy missing, or of another length than its header says, is
     * rebuilt whole. record is bound to header. translate finds a record in a source copy (sameHeader for files whose
     * copies all have the same header). A copy marked out of order (its records sound, but not following each other,
     * found by the joins of the file check) has every record compared with another copy instead, and a record that
     * differs is a bad record: replaced, never reordered. Copies marked out of order are never a source. Afterwards
     * the copy is opened afresh and every record read: true, and the marks cleared, if all are sound. The joins are
     * not checked here: the file check does that, and marks the copy again if they still break.
     */
    template<typename R, typename T>
    bool repair(const uint8_t copy, R &record, const T translate) {
        char path[DATA_PATH_LENGTH];

        forgetIfCopiesChanged();
        close();

        const bool pathMade = copy < copies && data_copy_reachable(copy) &&
                              data_copy_path(copy, name, path, sizeof(path));
        if (!pathMade) {
            return false;
        }

        copy_health_t &health = file_copy_health(slot, copy);
        const bool targetFound = findTarget(copy);

        if (!targetFound) {
            LOG_ERROR("ER1112", "%s: no sound header for copy %u, in it, in its set, or in a header copy", name,
                      (unsigned) copy + 1);
            return false;
        }

        const bool rebuild = !lengthRight(path);
        const bool present = file_exists(path);

        if (rebuild && present) {
            LOG_STATUS("%s: copy %u is not the length its header says, rebuilding it, %s", name, (unsigned) copy + 1,
                       path);
            unlink(path);
        }

        // Rebuilt whole, perhaps on an empty flash, where its folder is not there yet
        const bool foldersMade = !rebuild || make_parent_folders(path);
        const int targetDescriptor = !foldersMade ? -1
                                     : rebuild ? open_file(path, O_RDWR | O_CREAT | O_EXCL, 0666)
                                     : open_file(path, O_RDWR);

        if (targetDescriptor < 0) {
            LOG_ERROR("ER1113", "%s: copy %u could not be opened for repair, %s", name, (unsigned) copy + 1, path);
            return false;
        }

        const uint32_t repairedBefore = health.recordsRepaired;
        const uint32_t failedBefore = health.repairsFailed;

        wrapRepair(copy, targetDescriptor, rebuild, record, translate, health);
        ::close(targetDescriptor);
        close();

        // Read afresh, from the medium: what was refused or taken is forgotten
        refused &= ~(1u << copy);
        headersTaken &= ~(1u << copy);
        const bool sound = copySound(copy, record);
        close();

        health.damaged = !sound;
        health.outOfOrder = false;
        LOG_STATUS("%s: copy %u, %lu records rewritten, %lu in no other copy sound or not written", name,
                   (unsigned) copy + 1, (unsigned long) (health.recordsRepaired - repairedBefore),
                   (unsigned long) (health.repairsFailed - failedBefore));

        if (!sound) {
            LOG_ERROR("ER1114", "%s: copy %u still not sound after repair, %s", name, (unsigned) copy + 1, path);
            return false;
        }

        LOG_STATUS("%s: copy %u repaired, every record sound, %s", name, (unsigned) copy + 1, path);
        return true;
    }

    /*
     * Writes the header copies of the set of copy that are marked damaged afresh, from the header of the first copy of
     * the set holding it sound. True if every one marked is written and read back the same
     */
    bool repairHeaderCopies(const uint8_t copy) {
        char path[DATA_PATH_LENGTH];
        copy_health_t &health = file_copy_health(slot, data_set_first_copy(copy));
        bool allRepaired = true;

        // The header is used for writing: no copy stays open under it
        forgetIfCopiesChanged();
        close();

        for (uint8_t number = 0; number < data_header_copies(copy) && data_copy_reachable(copy); number++) {
            if (!health.headerCopyDamaged[number]) {
                continue;
            }

            const bool pathMade = data_header_copy_path(copy, number, name, path, sizeof(path));
            const bool repaired = pathMade && repairHeaderCopy(copy, number, path);

            health.headerCopyDamaged[number] = !repaired;
            allRepaired = allRepaired && repaired;
        }

        return allRepaired;
    }

    /*
     * Gives the copies of the set of copy another span, as the navigator chooses the flash set's: span, a header of
     * this file, is written alone into every copy of the set, then into the set's header copies, and each copy is
     * rebuilt by repair, every record from another set's copies and rebased (law 3). Interrupted, a copy is left of
     * another length than its header says: the file check finds it, and the repair goes on with the new span. The
     * counts of the copies' health are left as they were: a span rebuilt is not damage repaired. True if every copy of
     * the set was rebuilt, every record of it sound
     */
    template<typename R, typename T>
    bool respan(const uint8_t copy, const H &span, R &record, const T translate) {
        forgetIfCopiesChanged();
        close();

        bool written = true;

        for (uint8_t other = 0; other < copies && written; other++) {
            written = !same_data_set(copy, other) || writeHeaderAlone(other, span);
        }

        if (!written) {
            return false;
        }

        // The header copies, from the new header of the set's copies
        copy_health_t &first = file_copy_health(slot, data_set_first_copy(copy));

        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            first.headerCopyDamaged[number] = true;
        }

        bool rebuilt = repairHeaderCopies(copy);

        for (uint8_t other = 0; other < copies; other++) {
            if (!same_data_set(copy, other)) {
                continue;
            }

            copy_health_t &health = file_copy_health(slot, other);
            const copy_health_t before = health;
            const bool repaired = repair(other, record, translate);

            health.firstReadsFailed = before.firstReadsFailed;
            health.readsAgainFailed = before.readsAgainFailed;
            health.recordsRepaired = before.recordsRepaired;
            health.repairsFailed = before.repairsFailed;
            rebuilt = rebuilt && repaired;
        }

        return rebuilt;
    }

    // For translate: the same index, where the two copies have the same header, as copies of one set do
    static uint32_t sameHeader(const H &target, const uint32_t index, const H &source) {
        return target.sameContent(source) ? index : NOT_IN_COPY;
    }

    // The counts of every copy together, since the device started (file_copy_health)
    uint32_t allFirstReadsFailed() const {
        uint32_t total = 0;

        for (uint8_t copy = 0; copy < copies; copy++) {
            total += file_copy_health(slot, copy).firstReadsFailed;
        }

        return total;
    }

    uint32_t allReadsAgainFailed() const {
        uint32_t total = 0;

        for (uint8_t copy = 0; copy < copies; copy++) {
            total += file_copy_health(slot, copy).readsAgainFailed;
        }

        return total;
    }

    // The header of the open copy; read it only while isOpen()
    H header;

    // Copies refused since the device started
    uint32_t copiesRefused = 0;

private:
    const char *name;
    const uint8_t fileType;
    const uint8_t slot;             // Its place in DATA_FILES, where its copies' health is kept (file_copy_health)
    const size_t recordSize;
    const record_count_t recordCount;
    const uint8_t copies;           // The copies there are of it: the card's alone for background information

    int fileDescriptor = -1;
    int openCopy = -1;
    uint32_t refused = 0;           // A bit for each copy that did not check out
    uint32_t headersTaken = 0;      // A bit for each copy whose header is taken from a header copy
    uint32_t switchesSeen = 0;      // data_copies_switched() when refused was last cleared
    H openHeader;                   // The header of the open copy, as it was opened
    H target;                       // The header a copy under repair must have

    /*
     * Closes the open copy and opens it again, for the read again: FatFs keeps a sector buffer for each open file, and
     * a record read again on the same descriptor would come from it, not from the card. Opening the file drops the
     * buffer. The header is not read again: it checked out when the copy was opened. False if the copy cannot be
     * opened again; it is then refused.
     */
    bool reopen(const uint8_t copy) {
        char path[DATA_PATH_LENGTH];
        const bool pathMade = data_copy_path(copy, name, path, sizeof(path));

        data_before_read_again(path);
        ::close(fileDescriptor);
        fileDescriptor = pathMade ? open_file(path, O_RDONLY) : -1;

        if (fileDescriptor < 0) {
            LOG_ERROR("ER1111", "%s: copy %u could not be opened again, %s", name, (unsigned) copy + 1, path);
            openCopy = -1;
            refuse(copy);
            return false;
        }

        return true;
    }

    bool wrapCheck(const uint8_t copy, const char *path) {
        header.setFileDescriptor(fileDescriptor);
        header.reset();
        header.read();

        // The header from a header copy of the set instead: the length check below then shows whether it fits
        const bool headerSound = header.getState() == RecordState::Synced || headerFromCopies(copy, path);

        if (!headerSound) {
            LOG_ERROR("ER1104", "%s: header not sound, %s", name, path);
            return false;
        }

        if (header.getFileType() != fileType) {
            LOG_ERROR("ER1105", "%s: file type %u, expected %u, %s", name, (unsigned) header.getFileType(),
                      (unsigned) fileType, path);
            return false;
        }

        const off_t expected = (off_t) (H::bufferLength + (size_t) recordCount(header) * recordSize);
        const off_t length = lseek(fileDescriptor, 0, SEEK_END);

        if (length != expected) {
            LOG_ERROR("ER1106", "%s: %ld bytes, its header says %ld, %s", name, (long) length, (long) expected, path);
            return false;
        }

        return true;
    }

    /*
     * Reads the header from the first header copy of the set of copy that holds it sound. The header then points at
     * that closed file, and is only read: the copy is marked damaged, and its header rewritten by repair
     */
    bool headerFromCopies(const uint8_t copy, const char *path) {
        char headerPath[DATA_PATH_LENGTH];

        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            const bool pathMade = data_header_copy_path(copy, number, name, headerPath, sizeof(headerPath));
            const int headerDescriptor = pathMade ? open_file(headerPath, O_RDONLY) : -1;

            if (headerDescriptor < 0) {
                LOG_ERROR("ER1107", "%s: header copy %u is missing, %s", name, (unsigned) number + 1, headerPath);
                continue;
            }

            header.setFileDescriptor(headerDescriptor);
            header.reset();
            header.read();
            ::close(headerDescriptor);

            if (header.getState() == RecordState::Synced) {
                reportHeaderTaken(copy, number, path);
                return true;
            }

            LOG_ERROR("ER1109", "%s: header copy %u not sound either, %s", name, (unsigned) number + 1, headerPath);
        }

        return false;
    }

    // Once for each copy, as a copy refused is: the copy is opened again for every read outside a session
    void reportHeaderTaken(const uint8_t copy, const uint8_t number, const char *path) {
        file_copy_health(slot, copy).damaged = true;

        if ((headersTaken & (1u << copy)) != 0) {
            return;
        }

        LOG_ERROR("ER1108", "%s: header not sound, taken from header copy %u, %s", name, (unsigned) number + 1, path);
        headersTaken |= 1u << copy;
    }

    void refuse(const uint8_t copy) {
        refused |= 1u << copy;
        copiesRefused++;
        file_copy_health(slot, copy).damaged = true;
    }

    // After a switch between the navigator's copies and the self test's, the copies are others: what was refused is
    // forgotten
    void forgetIfCopiesChanged() {
        if (switchesSeen == data_copies_switched()) {
            return;
        }

        close();
        refused = 0;
        headersTaken = 0;
        switchesSeen = data_copies_switched();
    }

    // The header in the file at path into target: true if it is sound and of this file's type
    bool targetAt(const char *path) {
        const int descriptor = open_file(path, O_RDONLY);

        if (descriptor < 0) {
            return false;
        }

        target.setFileDescriptor(descriptor);
        target.reset();
        target.read();
        ::close(descriptor);

        return target.getState() == RecordState::Synced && target.getFileType() == fileType;
    }

    // The header copy must have, into target: its own, else another copy's of its set, else a header copy's
    bool findTarget(const uint8_t copy) {
        char path[DATA_PATH_LENGTH];

        const bool ownFound = data_copy_path(copy, name, path, sizeof(path)) && targetAt(path);
        if (ownFound) {
            return true;
        }

        for (uint8_t other = 0; other < copies; other++) {
            const bool siblingFound = other != copy && same_data_set(copy, other) && data_copy_reachable(other) &&
                                      data_copy_path(other, name, path, sizeof(path)) && targetAt(path);
            if (siblingFound) {
                LOG_STATUS("%s: the header of copy %u from copy %u", name, (unsigned) copy + 1, (unsigned) other + 1);
                return true;
            }
        }

        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            const bool headerCopyFound = data_header_copy_path(copy, number, name, path, sizeof(path)) &&
                                         targetAt(path);
            if (headerCopyFound) {
                LOG_STATUS("%s: the header of copy %u from header copy %u", name, (unsigned) copy + 1,
                           (unsigned) number + 1);
                return true;
            }
        }

        // An empty or formatted flash: a file the same in both sets takes the header of the set it is built from
        for (uint8_t other = 0; data_header_from_source(copy, fileType) && other < copies; other++) {
            const bool sourceFound = !same_data_set(copy, other) && data_copy_reachable(other) &&
                                     data_copy_path(other, name, path, sizeof(path)) && targetAt(path);
            if (sourceFound) {
                LOG_STATUS("%s: the header of copy %u from copy %u, of the set it is built from", name,
                           (unsigned) copy + 1, (unsigned) other + 1);
                return true;
            }
        }

        return false;
    }

    // Whether the file at path is there, and of the length target says
    bool lengthRight(const char *path) const {
        const int descriptor = open_file(path, O_RDONLY);

        if (descriptor < 0) {
            return false;
        }

        const off_t length = lseek(descriptor, 0, SEEK_END);
        ::close(descriptor);

        return length == (off_t) (H::bufferLength + (size_t) recordCount(target) * recordSize);
    }

    template<typename R, typename T>
    void wrapRepair(const uint8_t copy, const int targetDescriptor, const bool rebuild, R &record,
                    const T translate, copy_health_t &health) {
        // The header, where the copy's is not the one it must have; a copy rebuilt is empty
        const bool headerRight = !rebuild && headerSound(targetDescriptor) && header.sameContent(target);

        if (!headerRight) {
            header = target;
            header.saveInto(targetDescriptor, false);
        }

        if (header.getState() != RecordState::Synced) {
            LOG_ERROR("ER1115", "%s: the header of copy %u could not be written", name, (unsigned) copy + 1);
            return;
        }

        const uint32_t count = recordCount(target);
        const bool compareAll = health.outOfOrder;
        uint32_t failed = 0;

        for (uint32_t index = 0; index < count; index++) {
            file_progress(name, copy, index, count);
            header = target;
            const bool sound = !rebuild && recordSound(targetDescriptor, index, record);

            if (sound && !compareAll) {
                continue;
            }

            const R ours = record;
            const bool fetched = fetch(copy, index, record, translate);
            header = target;

            if (fetched) {
                record.placeAt(index);
            }

            // Out of order: a sound record that differs from another copy's is a bad record
            const bool agrees = sound && fetched && record.sameFields(ours);
            const bool kept = sound && (!fetched || agrees);

            if (kept) {
                continue;
            }

            if (sound) {
                LOG_ERROR("ER1121", "%s: record %lu of copy %u sound, but not the record of the other copies: replaced",
                          name, (unsigned long) index, (unsigned) copy + 1);
            }

            if (fetched) {
                record.saveInto(targetDescriptor, false);
            }

            const bool written = fetched && record.getState() == RecordState::Synced;
            health.recordsRepaired += written ? 1 : 0;
            health.repairsFailed += written ? 0 : 1;
            failed += written ? 0 : 1;

            // The first only: a copy rebuilt with no source would give one for every record
            if (!written && failed == 1) {
                LOG_ERROR("ER1116", "%s: record %lu of copy %u: in no other copy sound, or not written", name,
                          (unsigned long) index, (unsigned) copy + 1);
            }
        }

        const int synced = fsync(targetDescriptor);

        if (synced != 0) {
            LOG_ERROR("ER1117", "%s: copy %u could not be synced after repair", name, (unsigned) copy + 1);
        }
    }

    // The header of the file under repair into header: true if sound
    bool headerSound(const int descriptor) {
        header.setFileDescriptor(descriptor);
        header.reset();
        header.read();

        return header.getState() == RecordState::Synced;
    }

    // The record at index of the file under repair, read under target: true if sound
    template<typename R>
    bool recordSound(const int descriptor, const uint32_t index, R &record) {
        record.setFileDescriptor(descriptor);
        record.reset();
        record.readAt(index);

        return record.getState() == RecordState::Synced;
    }

    // The record at index of copy, read into record from the first other copy holding it sound; header is then the
    // source's
    template<typename R, typename T>
    bool fetch(const uint8_t copy, const uint32_t index, R &record, const T translate) {
        for (uint8_t source = 0; source < copies; source++) {
            const bool opened = source != copy && !file_copy_health(slot, source).outOfOrder && open(source);
            if (!opened) {
                continue;
            }

            header = openHeader;
            const uint32_t sourceIndex = translate(target, index, header);

            if (sourceIndex == NOT_IN_COPY || sourceIndex >= recordCount(header)) {
                continue;
            }

            record.setFileDescriptor(fileDescriptor);
            record.reset();
            record.readAt(sourceIndex);

            if (record.getState() == RecordState::Synced) {
                return true;
            }
        }

        return false;
    }

    // Opens copy afresh and reads every record: true if it checks out and all are sound
    template<typename R>
    bool copySound(const uint8_t copy, R &record) {
        const bool opened = open(copy);
        if (!opened) {
            return false;
        }

        uint32_t failed = 0;
        const uint32_t count = recordCount(header);

        for (uint32_t index = 0; index < count; index++) {
            record.setFileDescriptor(fileDescriptor);
            record.reset();
            record.readAt(index);
            failed += record.getState() == RecordState::Synced ? 0 : 1;
        }

        return failed == 0;
    }

    // A copy made afresh, holding the header span alone: what repair then rebuilds it to
    bool writeHeaderAlone(const uint8_t copy, const H &span) {
        char path[DATA_PATH_LENGTH];
        const bool pathMade = data_copy_reachable(copy) && data_copy_path(copy, name, path, sizeof(path));

        if (!pathMade) {
            LOG_ERROR("ER1122", "%s: copy %u is not on a medium in use, and cannot be given another span", name,
                      (unsigned) copy + 1);
            return false;
        }

        const bool present = file_exists(path);

        if (present) {
            unlink(path);
        }

        const int descriptor = make_parent_folders(path) ? open_file(path, O_RDWR | O_CREAT | O_EXCL, 0666) : -1;

        if (descriptor < 0) {
            LOG_ERROR("ER1123", "%s: copy %u could not be made afresh, %s", name, (unsigned) copy + 1, path);
            return false;
        }

        header = span;
        header.saveInto(descriptor);
        ::close(descriptor);

        if (header.getState() != RecordState::Synced) {
            LOG_ERROR("ER1124", "%s: the new header of copy %u could not be written, %s", name, (unsigned) copy + 1,
                      path);
            return false;
        }

        LOG_STATUS("%s: copy %u made afresh with its new span, to be rebuilt, %s", name, (unsigned) copy + 1, path);
        return true;
    }

    // One header copy written afresh from the first copy of its set holding a sound header, and read back
    bool repairHeaderCopy(const uint8_t copy, const uint8_t number, const char *path) {
        char copyPath[DATA_PATH_LENGTH];
        bool found = false;

        for (uint8_t source = 0; source < copies && !found; source++) {
            found = same_data_set(copy, source) && data_copy_reachable(source) &&
                    data_copy_path(source, name, copyPath, sizeof(copyPath)) && targetAt(copyPath);
        }

        if (!found) {
            LOG_ERROR("ER1118", "%s: no copy of the set holds a sound header for header copy %u", name,
                      (unsigned) number + 1);
            return false;
        }

        const bool present = file_exists(path);

        if (present) {
            unlink(path);
        }

        const int descriptor = make_parent_folders(path) ? open_file(path, O_RDWR | O_CREAT | O_EXCL, 0666) : -1;

        if (descriptor < 0) {
            LOG_ERROR("ER1119", "%s: header copy %u could not be made, %s", name, (unsigned) number + 1, path);
            return false;
        }

        const H written = target;
        header = target;
        header.saveInto(descriptor);
        ::close(descriptor);

        const bool readBack = targetAt(path) && target.sameContent(written);

        if (!readBack) {
            LOG_ERROR("ER1120", "%s: header copy %u not read back as written, %s", name, (unsigned) number + 1, path);
            return false;
        }

        LOG_STATUS("%s: header copy %u written afresh, %s", name, (unsigned) number + 1, path);
        return true;
    }
};

#endif //NAVIPUTER_DATA_FILES_H
