//
// The result log, written here: an audit log of every calculation
//

#ifndef NAVIPUTER_RESULT_LOG_H
#define NAVIPUTER_RESULT_LOG_H
#include <stars_types.h>
#include <records.h>
#include <file_formats.h>
#include <fcntl.h>

/*
 * The result log: an audit log of every calculation, never rewritten, kept when observations are cleared: the history
 * (info/file-hardening.md), a log of positions that may document a voyage. Three append-only files: the results, and
 * for each result a copy of every observation in the list, and its pool intercepts. A result points to its first
 * observation and intercept, and holds how many there are.
 *
 * It is kept at several places (result_log_path, records.h): on the card in as many copies as the masters, in the
 * flash's history without the card, and the last result alone in the flash, for the plot. A result is written first
 * to the history in use, and copied from there to the other places, its lines given their places there (law 3).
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
    double observedAltitude = 0;    // Radians, Ho: above the geodetic horizon, index, dip, refraction and limb applied
    double azimuth = 0;             // Radians, true, from the fix
    double rightAscension = 0;      // Radians, apparent, of date, topocentric: seen from the fix, parallax in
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

    // name: the file's name at every place
    ArchiveFile(const char *name, const uint8_t fileType) : name(name), fileType(fileType) { }

    // The file at a place of the result log, its folder made; false if there is no path for it
    bool setPlace(const uint8_t place) {
        filePath[0] = 0;
        return result_log_path(place, name, filePath, sizeof(filePath));
    }

    const char *path() const {
        return filePath;
    }

    // Whether the file must start over: there is none, or it is not of this type, as one from before a change of
    // layout. A header damaged with its type intact is not: it is left to the file check and repair
    bool toStartOver() const {
        return !file_exists(filePath) || !file_of_type(filePath, fileType);
    }

    /*
     * Opens the file; with startOver, made again, empty (ResultLog::begin starts the three files over together). Returns
     * false if it cannot be opened, or its header cannot be read
     */
    bool open(const bool startOver) {
        state = RecordState::Corrupt;

        // Made again: nothing of the old file is left past the new header
        const bool removed = !startOver || !file_exists(filePath) || unlink(filePath) == 0;

        if (!removed) {
            LOG_ERROR("ER0398", "Result log file %s could not be started over", filePath);
            return false;
        }

        // O_CREAT on a file that is there does not open it on the card: opened as it is, or made
        file = own_file_t();
        file.primary = file_exists(filePath) ? open_file(filePath, O_RDWR)
                                             : open_file(filePath, O_RDWR | O_CREAT | O_EXCL, 0666);

        if (file.primary < 0) {
            LOG_ERROR("ER0376", "Could not open result log file %s", filePath);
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

        const int syncedFile = fsync(file.primary);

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

    const char *name;
    const uint8_t fileType;
    char filePath[DATA_PATH_LENGTH] = {};
    ArchiveHeader header;
    RECORD record;
    RecordState state = RecordState::Empty;
    own_file_t file;            // The one file at its place: no mirror
    uint32_t count = 0;
};


/*
 * The time log (NaviFication formats/time_log.toml): every time sight taken, with what was found from it, appended and
 * never rewritten. Of the history, as the result log is, at its places but the last result's: on the card in as many
 * copies as the masters, in the flash's history without the card. Written only, for now
 */
typedef enum : uint8_t { TIME_METHOD_LUNAR_DISTANCE = 1 } time_method_t;

typedef struct time_entry_t {
    uint8_t method = TIME_METHOD_LUNAR_DISTANCE;
    uint8_t body = SOLAR_INVALID;
    timepoint_t watch;              // The watch's time when the sight was taken, as typed, to the second
    double measured = 0;            // Radians, the sextant's reading as typed
    double indexCorrection = 0;     // Radians, added to the reading
    uint8_t placeSource = 0;        // plan_place_t
    file_string placeName = {};
    double latitude = 0;            // Degrees, geodetic
    double longitude = 0;
    uint8_t outcome = 0;            // lunar_time_t's
    timepoint_t found;              // UTC, all zero without a time found
    bool farLimb = false;
    double rate = 0;                // Radians a second, signed
    double positionSeconds = 0;
} time_entry_t;

static_assert(TIME_LOG_HEADER_SIZE == 17, "the time log's header is the result log's, ArchiveHeader");

class TimeRecord : public TimeLogRecordLayout {
public:
    typedef time_entry_t entry_t;

    uint32_t getLineIndex() const {
        return getLine();
    }
    void setLineIndex(const uint32_t index) {
        placeAt(index);
    }

    void setEntry(const time_entry_t &entry);

    void getEntry(time_entry_t *entry) const;

    void saveLine() {
        save(false);
    }
};

// The time log at a place of the result log: the card's copies and the flash's history, not the last result's
inline bool time_log_place(const uint8_t place) {
    return place < RESULT_LOG_LAST;
}

/*
 * A time sight, appended to the time log in the history in use and then in every other copy of it on the card. True if
 * every copy in use has it
 */
bool log_time_sight(const time_entry_t &entry);

/*
 * The flash's time log, written without the card, added to every copy on the card, and deleted from the flash once
 * every copy has it. True if there was none, or it is added everywhere
 */
bool add_flash_times_to_card();

// Deletes the time log at a place; true if it is not left
bool remove_time_log(uint8_t place);

// The time log at a place, to read: for the self test
ArchiveFile<TimeRecord> &time_log_at(uint8_t place);


/*
 * The watch's rate (timekeeping.md), from its errors at the times the lunar distances found: a straight line by least
 * squares, seconds a day, rated only from sights an hour apart or more; else the error alone (watch_rate.cpp)
 */
typedef struct watch_rate_t {
    size_t points = 0;
    bool rated = false;
    double secondsPerDay = 0;   // Gaining positive
    double errorAtLast = 0;     // Seconds the watch was ahead at the last sight, by the line
    double spanDays = 0;
    double rms = 0;             // Seconds, of the errors about the line
    timepoint_t last;           // The last sight's time found; zero without one
} watch_rate_t;

watch_rate_t fit_watch_rate(const double *julianDates, const double *errors, size_t count);

// The watch's error at a time sight, seconds ahead, its times' Julian dates set; false if the sight found no time
bool watch_error_of(time_entry_t *entry, double *error);

// The most sights the rate is fitted to: the latest, as a watch's rate drifts with the temperature over a voyage
constexpr size_t WATCH_RATE_MOST_POINTS = 64;

// The sights a rate is fitted to, given in order, the latest WATCH_RATE_MOST_POINTS kept
class WatchRateSights {
public:
    void clear() { count = 0; }
    void add(const time_entry_t &entry, double error);
    watch_rate_t fit() const;
    size_t size() const { return count; }

private:
    double julianDates[WATCH_RATE_MOST_POINTS] = {};
    double errors[WATCH_RATE_MOST_POINTS] = {};
    timepoint_t last;
    size_t count = 0;
};

// The watch's rate from the time log of the history in use, as Time > Watch rate shows it; sights the log holds in all
watch_rate_t watch_rate_now(uint32_t *sights);

// The result log at one of its places (result_log_path)
class ResultLog {
public:
    explicit ResultLog(const uint8_t place) : place(place) { }

    ArchiveFile<ResultRecord> results = ArchiveFile<ResultRecord>(FILE_NAME_RESULTS, FILE_TYPE_RESULTS);
    ArchiveFile<ResultObservationRecord> observations =
        ArchiveFile<ResultObservationRecord>(FILE_NAME_RESULT_OBSERVATIONS, FILE_TYPE_RESULT_OBSERVATIONS);
    ArchiveFile<ResultInterceptRecord> intercepts =
        ArchiveFile<ResultInterceptRecord>(FILE_NAME_RESULT_INTERCEPTS, FILE_TYPE_RESULT_INTERCEPTS);

    /*
     * Opens all three files; false if any cannot be opened, and then none is left open. With startOver, or when one
     * is missing or of another layout, the three are made again, empty
     */
    bool begin(bool startOver = false);
    void end();

    // Observations and intercepts first, then the results, so that a result never points past the lines it has
    bool commit();

    // Whether its results file is there
    bool exists();

    // Deletes its three files; true if none is left
    bool remove();

    /*
     * Adds result index of another log, both open, with its observations and intercepts, each line appended here and
     * the result pointing to them here (law 3). Committed
     */
    bool copyResult(ResultLog &from, uint32_t index);

    // Whether its last result is result index of another log, both open: the same fix from the same sights
    bool lastIs(ResultLog &from, uint32_t index);

    uint8_t getPlace() const {
        return place;
    }

private:
    const uint8_t place;

    bool setPlaces();
};

// The result log at every place: the card's copies, the flash's history, and the last result in the flash
extern ResultLog resultLogs[RESULT_LOG_PLACES];

/*
 * The last result of a log, open, written there first, copied to every other place in use: the card's other copies,
 * and the flash's last result, made again with it alone. True if every copy was written
 */
bool spread_result(ResultLog &from);

// The log to show the last result from: the flash's last result where it is there, else the history in use
ResultLog &last_result_log();

// The result log at every place in use deleted, of the navigator's or the self test's set: true if none is left
bool remove_result_logs();

#endif //NAVIPUTER_RESULT_LOG_H
