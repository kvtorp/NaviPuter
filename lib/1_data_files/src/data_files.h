//
// The data files NaviMeris makes, in all their copies: a file that reads each record from the first copy holding it
// sound (file hardening, info/file-hardening.md). Where the copies are is in records.h, data_copy_path. The copies of a
// file form one whole; the file classes built on DataFile choose among them, so what reads their content never has to
// know there are copies.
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
 * (use_test_data_copies).
 */
template<typename H>
class DataFile {
public:
    typedef uint32_t (*record_count_t)(const H &header);

    // name: the file's name in every copy. recordCount: how many records a header says its file holds
    DataFile(const char *name, const uint8_t fileType, const size_t recordSize, const record_count_t recordCount)
        : name(name), fileType(fileType), recordSize(recordSize), recordCount(recordCount) { }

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

        for (int attempt = -1; attempt < DATA_COPIES; attempt++) {
            // The open copy first, then the copies in order
            const int copy = attempt < 0 ? openCopy : attempt;

            if (copy < 0 || (attempt >= 0 && copy == openCopy)) {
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

            firstReadsFailed[copy]++;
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
                // TODO repair (info/file-hardening.md): rewrite this record from the good read
                LOG_STATUS("%s: record %lu of copy %d sound when read again", name, (unsigned long) index, copy + 1);
                return RecordState::Synced;
            }

            // TODO repair (info/file-hardening.md): rewrite this record from a copy holding it sound, rebased
            readsAgainFailed[copy]++;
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

        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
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

        if (copy >= DATA_COPIES || (refused & (1u << copy)) != 0) {
            return false;
        }

        char path[DATA_PATH_LENGTH];
        const bool pathMade = data_copy_path(copy, name, path, sizeof(path));
        fileDescriptor = pathMade ? ::open(path, O_RDONLY) : -1;

        if (fileDescriptor < 0) {
            // TODO repair (info/file-hardening.md): rebuild this copy from another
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

    // The header of the open copy; read it only while isOpen()
    H header;

    /*
     * Counts since the device started, for the system store to come (info/file-hardening.md), by copy: records not
     * sound on the first read, and those still not sound when read again. The difference is the transient misreads;
     * a rising count of the second is a medium getting worse.
     */
    uint32_t firstReadsFailed[DATA_COPIES] = {};
    uint32_t readsAgainFailed[DATA_COPIES] = {};
    uint32_t copiesRefused = 0;

    // The counts of every copy together
    uint32_t allFirstReadsFailed() const {
        uint32_t total = 0;

        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            total += firstReadsFailed[copy];
        }

        return total;
    }

    uint32_t allReadsAgainFailed() const {
        uint32_t total = 0;

        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            total += readsAgainFailed[copy];
        }

        return total;
    }

private:
    const char *name;
    const uint8_t fileType;
    const size_t recordSize;
    const record_count_t recordCount;

    int fileDescriptor = -1;
    int openCopy = -1;
    uint32_t refused = 0;           // A bit for each copy that did not check out
    uint32_t headersTaken = 0;      // A bit for each copy whose header is taken from a header copy
    uint32_t switchesSeen = 0;      // data_copies_switched() when refused was last cleared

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
        fileDescriptor = pathMade ? ::open(path, O_RDONLY) : -1;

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
            // TODO repair (info/file-hardening.md): rewrite the header from another copy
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
     * that closed file, and is only read: DataFile never saves a header
     */
    bool headerFromCopies(const uint8_t copy, const char *path) {
        char headerPath[DATA_PATH_LENGTH];

        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            const bool pathMade = data_header_copy_path(copy, number, name, headerPath, sizeof(headerPath));
            const int headerDescriptor = pathMade ? ::open(headerPath, O_RDONLY) : -1;

            if (headerDescriptor < 0) {
                LOG_ERROR("ER1107", "%s: header copy %u is missing, %s", name, (unsigned) number + 1, headerPath);
                continue;
            }

            header.setFileDescriptor(headerDescriptor);
            header.reset();
            header.read();
            ::close(headerDescriptor);

            if (header.getState() == RecordState::Synced) {
                // TODO repair (info/file-hardening.md): rewrite the header of the copy from this one
                reportHeaderTaken(copy, number, path);
                return true;
            }

            LOG_ERROR("ER1109", "%s: header copy %u not sound either, %s", name, (unsigned) number + 1, headerPath);
        }

        return false;
    }

    // Once for each copy, as a copy refused is: the copy is opened again for every read outside a session
    void reportHeaderTaken(const uint8_t copy, const uint8_t number, const char *path) {
        if ((headersTaken & (1u << copy)) != 0) {
            return;
        }

        LOG_ERROR("ER1108", "%s: header not sound, taken from header copy %u, %s", name, (unsigned) number + 1, path);
        headersTaken |= 1u << copy;
    }

    void refuse(const uint8_t copy) {
        refused |= 1u << copy;
        copiesRefused++;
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
};

#endif //NAVIPUTER_DATA_FILES_H
