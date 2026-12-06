//
// The result log, written here: an audit log of every calculation
//

#ifndef NAVIPUTER_RESULT_LOG_H
#define NAVIPUTER_RESULT_LOG_H
#include <stars_types.h>
#include <records.h>
#include <fcntl.h>

// Working files: the navigator's, or the self test's, see working_path in records.h
static constexpr working_path_t ASTRO_RESULTS = { "/sd/navi/results.bin", "/sd/navi/test/results.bin" };
static constexpr working_path_t ASTRO_RESULT_OBSERVATIONS = {
    "/sd/navi/result-observations.bin", "/sd/navi/test/result-observations.bin" };
static constexpr working_path_t ASTRO_RESULT_INTERCEPTS = {
    "/sd/navi/result-intercepts.bin", "/sd/navi/test/result-intercepts.bin" };


/*
 * The result log: an audit log of every calculation, never rewritten, kept when observations are cleared. Three
 * append-only files: the results, and for each result a copy of every observation in the list, and its pool
 * intercepts. A result points to its first observation and intercept, and holds how many there are.
 */

// One calculation
typedef struct result_entry_t {
    timepoint_t earliestObservation; // Time of the earliest observation logged with it, to the second; zero if none
    fix_result_t fix;
    uint32_t firstObservation = 0;  // In the result observations file
    uint32_t observationCount = 0;
    uint32_t firstIntercept = 0;    // In the result intercepts file
    uint32_t interceptCount = 0;
} result_entry_t;

// One observation as it was at a calculation. The reduction is the one at the fix; all zero without one, or for an
// observation that could not be reduced
typedef struct result_observation_t {
    uint32_t number = 0;            // In the observation list, at the time
    uint8_t state = 0;              // observation_t state, the verdict included
    uint8_t body = SOLAR_INVALID;
    timepoint_t time;               // Date and time to the second are kept
    double rawSight = 0;            // Radians, as entered
    int8_t limb = LIMB_CENTER;
    double indexCompensation = 0;   // Radians
    double heightOfEye = 0;         // Meters
    double observedAltitude = 0;    // Radians, geocentric: dip, refraction, limb and parallax applied
    double azimuth = 0;             // Radians, true, from the fix
    double rightAscension = 0;      // Radians, apparent, of date
    double declination = 0;         // Radians, apparent, of date
    double greenwichHourAngle = 0;  // Radians
    double residual = 0;            // nm, observed minus computed altitude at the fix: positive is towards the body
} result_observation_t;

// One pool intercept of a calculation, at its final location
typedef struct result_intercept_t {
    uint32_t leftObservation = 0;   // Numbers in the observation list, at the time
    uint32_t rightObservation = 0;
    bool averaged = false;          // Averaged into the fix in the last iteration
    Vector3D location = {};         // Earth-fixed geocentric unit vector
} result_intercept_t;


/***
 * Header of each result log file:
 * File type 1 byte
 * Number of lines 4 bytes
 * Write mark 10 bytes: device 6, boot 4 (MarkedHeader, records.h)
 * Checksum 2 bytes
 */
class ArchiveHeader : public MarkedHeader<17> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType(const uint8_t fileType) {
        updateByte(0, fileType);
    }

    uint32_t getLineCount() const {
        return getInteger(1);
    }
    void setLineCount(const uint32_t count) {
        updateInteger(1, count);
    }

    // Every header saved carries the write mark of this boot
    void saveHeader() {
        markWrite();
        save();
    }
};

/***
 * Result line:
 * Result index 4 bytes
 * Earliest observation: year 2 bytes, month, day, hour, minute, second 1 byte each
 * Outcome 1 byte, shape 1 byte, legendary 1 byte
 * Latitude, longitude 8 bytes each, degrees geodetic
 * Location, earth-fixed geocentric, 3 doubles, 24 bytes
 * CEP50, CEP75 8 bytes each, nm; shape ratio 8 bytes; shape ratio threshold 8 bytes
 * Sights, inaccurate, suspect, used, intercepts, pool, averaged, iterations 4 bytes each
 * First observation, observation count, first intercept, intercept count 4 bytes each
 * Run course, degrees, run speed, knots, run distance, nm, 8 bytes each
 * Fix time: year 2 bytes, month, day, hour, minute, second 1 byte each
 * Checksum 2 bytes
 */
class ResultRecord : public LineRecord<167, ArchiveHeader::bufferLength> {
public:
    typedef result_entry_t entry_t;

    uint32_t getLineIndex() const {
        return getInteger(0);
    }
    void setLineIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    void setEntry(const result_entry_t &entry);

    void getEntry(result_entry_t *entry) const;

    // Flushed by the archive before its header is written
    void saveLine() {
        save(false);
    }

protected:

    uint32_t getIndex() const override { return getLineIndex(); }
};

/***
 * Result observation line:
 * Line index 4 bytes
 * Number in the observation list 4 bytes
 * State 1 byte, body 1 byte
 * Time: year 2 bytes, month, day, hour, minute, second 1 byte each
 * Raw sight 8 bytes, limb 1 byte, index compensation 8 bytes, height of eye 8 bytes
 * Observed altitude, azimuth, right ascension, declination, Greenwich hour angle, residual 8 bytes each
 * Checksum 2 bytes
 */
class ResultObservationRecord : public LineRecord<92, ArchiveHeader::bufferLength> {
public:
    typedef result_observation_t entry_t;

    uint32_t getLineIndex() const {
        return getInteger(0);
    }
    void setLineIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    void setEntry(const result_observation_t &entry);

    void getEntry(result_observation_t *entry) const;

    void saveLine() {
        save(false);
    }

protected:

    uint32_t getIndex() const override { return getLineIndex(); }
};

/***
 * Result intercept line:
 * Line index 4 bytes
 * Left and right observation numbers in the observation list 4 bytes each
 * Averaged 1 byte, 0 or 1
 * Location, earth-fixed geocentric, 3 doubles, 24 bytes
 * Checksum 2 bytes
 */
class ResultInterceptRecord : public LineRecord<39, ArchiveHeader::bufferLength> {
public:
    typedef result_intercept_t entry_t;

    uint32_t getLineIndex() const {
        return getInteger(0);
    }
    void setLineIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    void setEntry(const result_intercept_t &entry);

    void getEntry(result_intercept_t *entry) const;

    void saveLine() {
        save(false);
    }

protected:

    uint32_t getIndex() const override { return getLineIndex(); }
};


/*
 * An append-only file of one record type. Lines are appended without flushing; commit flushes them and then counts
 * them in the header, so an interrupted append leaves uncounted lines, never a counted missing one.
 */
template<typename RECORD>
class ArchiveFile {
public:
    typedef typename RECORD::entry_t entry_t;

    ArchiveFile(const working_path_t &paths, const uint8_t fileType) : paths(paths), fileType(fileType) { }

    // Whether the file must start over: there is none, or no copy is of this type, as one from before a change of
    // layout. A header damaged with its type intact is not: it is left to the file check and repair
    bool toStartOver() const {
        return !own_file_exists(path()) || !own_file_of_type(path(), fileType);
    }

    /*
     * Opens the file; with startOver, made again, empty (ResultLog::begin starts the three files over together). Returns
     * false if it cannot be opened, or its header cannot be read
     */
    bool open(const bool startOver) {
        state = RecordState::Corrupt;
        file = open_own_file(path(), true);

        if (file.primary < 0) {
            LOG_ERROR("ER0376", "Could not open result log file %s", path());
            return false;
        }

        const bool restarted = !startOver || restart_own_file(file, path());

        if (!restarted) {
            LOG_ERROR("ER0398", "Result log file %s could not be started over", path());
            close();
            return false;
        }

        header.setFileDescriptors(file);
        record.setFileDescriptors(file);
        header.reset();

        if (startOver) {
            header.setFileType(fileType);
            header.setLineCount(0);
            header.saveHeader();
        } else {
            header.read();
        }

        if (header.getState() != RecordState::Synced || header.getFileType() != fileType) {
            LOG_ERROR("ER0377", "Result log file %s has no valid header; the file check and repair see to it", path());
            close();
            return false;
        }

        count = header.getLineCount();
        state = RecordState::Synced;
        return true;
    }

    void close() {
        close_own_file(file);
        state = RecordState::Empty;
    }

    // Lines in the file, the appended but not yet committed ones included
    uint32_t getCount() const {
        return count;
    }

    bool append(const entry_t &entry) {
        if (state != RecordState::Synced) {
            LOG_ERROR("ER0378", "Result log file %s not available for append", path());
            return false;
        }

        record.reset();
        record.setLineIndex(count);
        record.setEntry(entry);
        record.saveLine();

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER0379", "Result log line %lu could not be written to %s", (unsigned long) count, path());
            return false;
        }

        count++;
        return true;
    }

    bool commit() {
        if (state != RecordState::Synced) {
            LOG_ERROR("ER0380", "Result log file %s not available for commit", path());
            return false;
        }

        // The flash copy was written line by line with the card's; flushed here as the card's is
        const int syncedFile = fsync(file.primary);
        const int syncedMirror = file.mirror >= 0 ? fsync(file.mirror) : 0;

        if (syncedMirror != 0) {
            LOG_ERROR("ER0397", "Result log file %s: the flash copy's lines could not be flushed", path());
        }


        if (syncedFile != 0) {
            LOG_ERROR("ER0381", "Result log file %s lines could not be flushed", path());
            return false;
        }

        header.setLineCount(count);
        header.saveHeader();

        if (header.getState() != RecordState::Synced) {
            LOG_ERROR("ER0382", "Result log file %s header could not be written", path());
            state = RecordState::Corrupt;
            return false;
        }

        return true;
    }

    bool get(const uint32_t number, entry_t *entry) {
        if (state != RecordState::Synced) {
            LOG_ERROR("ER0383", "Result log file %s not available for reading", path());
            return false;
        }

        if (number >= header.getLineCount()) {
            LOG_ERROR("ER0384", "Line %lu not in result log file %s", (unsigned long) number, path());
            return false;
        }

        record.reset();
        record.readAt(number);

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER0385", "Line %lu of result log file %s could not be read", (unsigned long) number, path());
            return false;
        }

        record.getEntry(entry);
        return true;
    }

private:

    // In the set of working files in use
    const char *path() const {
        return working_path(paths);
    }

    const working_path_t paths;
    const uint8_t fileType;
    ArchiveHeader header;
    RECORD record;
    RecordState state = RecordState::Empty;
    own_file_t file;            // On the card and in the flash (open_own_file)
    uint32_t count = 0;
};


class ResultLog {
public:

    ArchiveFile<ResultRecord> results = ArchiveFile<ResultRecord>(ASTRO_RESULTS, FILE_TYPE_RESULTS);
    ArchiveFile<ResultObservationRecord> observations =
        ArchiveFile<ResultObservationRecord>(ASTRO_RESULT_OBSERVATIONS, FILE_TYPE_RESULT_OBSERVATIONS);
    ArchiveFile<ResultInterceptRecord> intercepts =
        ArchiveFile<ResultInterceptRecord>(ASTRO_RESULT_INTERCEPTS, FILE_TYPE_RESULT_INTERCEPTS);

    // Opens all three files; false if any cannot be opened, and then none is left open
    bool begin();
    void end();

    // Observations and intercepts first, then the results, so that a result never points past the lines it has
    bool commit();
};


extern ResultLog resultLog;

#endif //NAVIPUTER_RESULT_LOG_H
