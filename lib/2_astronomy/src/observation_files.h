//
// The working files of a calculation, written here: the observations, and the intercepts and fixes made from them
//

#ifndef NAVIPUTER_OBSERVATION_FILES_H
#define NAVIPUTER_OBSERVATION_FILES_H
#include <stars_types.h>
#include <records.h>
#include <type_traits>

// Working files: the navigator's, or the self test's, see working_path in records.h
static constexpr working_path_t ASTRO_OBSERVATIONS = {
    "/sd/navi/observations.bin", "/sd/navi/test/observations.bin" };
static constexpr working_path_t ASTRO_INTERCEPTS = { "/sd/navi/intercepts.bin", "/sd/navi/test/intercepts.bin" };
static constexpr working_path_t ASTRO_FIXES = { "/sd/navi/fixes.bin", "/sd/navi/test/fixes.bin" };

static_assert(std::is_trivially_copyable<observation_t>::value, "observation_t is stored by memcpy");


/***
 * Observations header:
 * File type 1 byte
 * Number of observations 4 bytes
 * Write mark 10 bytes: device 6, boot 4 (MarkedHeader, records.h)
 * Checksum 2 bytes
 */
class ObservationsHeader : public MarkedHeader<17> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType() {
        updateByte(0, FILE_TYPE_OBSERVATIONS);
    }

    uint32_t getObservationCount() const {
        return getInteger(1);
    }
    void setObservationCount(const uint32_t count) {
        updateInteger(1, count);
    }

    // Every header saved carries the write mark of this boot
    void saveHeader() {
        markWrite();
        save();
    }
};

/***
 * Observation line:
 * Observation number 4 bytes
 * observation_t sizeof(observation_t) bytes, raw memory image
 * Checksum 2 bytes
 *
 * Being a raw image, any change to observation_t invalidates existing files. Once the device is in use by others,
 * a change to observation_t should increment FILE_TYPE_OBSERVATIONS (and possibly provide a conversion).
 */
class ObservationRecord : public LineRecord<4 + sizeof(observation_t) + 2, ObservationsHeader::bufferLength> {
public:

    uint32_t getObservationNumber() const {
        return getInteger(0);
    }
    void setObservationNumber(const uint32_t number) {
        updateInteger(0, number);
    }

    bool getObservation(observation_t *observation) const;
    void setObservation(const observation_t *observation);

    void saveObservation() {
        save();
    }

protected:
    static constexpr size_t OBSERVATION_OFFSET = 4;

    uint32_t getIndex() const override { return getObservationNumber(); }
};


/***
 * Intercepts header:
 * File type 1 byte
 * Number of intercepts 4 bytes
 * Write mark 10 bytes: device 6, boot 4 (MarkedHeader, records.h)
 * Checksum 2 bytes
 */
class InterceptsHeader : public MarkedHeader<17> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType() {
        updateByte(0, FILE_TYPE_INTERCEPTS);
    }

    uint32_t getInterceptCount() const {
        return getInteger(1);
    }
    void setInterceptCount(const uint32_t count) {
        updateInteger(1, count);
    }

    // Every header saved carries the write mark of this boot
    void saveHeader() {
        markWrite();
        save();
    }
};

/***
 * Intercept line:
 * Intercept index 4 bytes
 * Left observation index 4 bytes
 * Right observation index 4 bytes
 * In use 1 byte, 0 or 1
 * Intercept, earth-fixed geocentric location, 3 doubles, 24 bytes
 * Checksum 2 bytes
 */
class InterceptRecord : public LineRecord<39, InterceptsHeader::bufferLength> {
public:

    uint32_t getInterceptIndex() const {
        return getInteger(0);
    }
    void setInterceptIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    uint32_t getLeftObservation() const {
        return getInteger(4);
    }
    uint32_t getRightObservation() const {
        return getInteger(8);
    }
    void setObservations(const uint32_t left, const uint32_t right) {
        updateInteger(4, left);
        updateInteger(8, right);
    }

    bool getInUse() const {
        return getByte(12) != 0;
    }
    void setInUse(const bool inUse) {
        updateByte(12, inUse ? 1 : 0);
    }

    Vector3D getIntercept() const {
        return { .x = getDouble(13), .y = getDouble(21), .z = getDouble(29) };
    }
    void setIntercept(const Vector3D &intercept) {
        updateDouble(13, intercept.x);
        updateDouble(21, intercept.y);
        updateDouble(29, intercept.z);
    }

    void saveIntercept() {
        save();
    }

protected:

    uint32_t getIndex() const override { return getInterceptIndex(); }
};


/*
 * The intercepts computed from the observation list. Recreated from scratch by every computation.
 */
class InterceptList {
public:

    // Deletes any existing file and starts a new, empty one, left open; end() closes it
    bool create();
    // Opens the existing file; end() closes it
    bool begin();
    void end();

    // These require the list to be open, by create() or begin()
    uint32_t getInterceptCount();
    bool getIntercept(uint32_t number, Vector3D *intercept);
    // The observations an intercept was made from, and whether it is in use
    bool getUsage(uint32_t number, uint32_t *leftObservation, uint32_t *rightObservation, bool *inUse);
    bool setInUse(uint32_t number, bool inUse);

    // Adds an intercept made from the two observations; returns its index in number
    bool addIntercept(uint32_t leftObservation, uint32_t rightObservation, const Vector3D &intercept, bool inUse,
                      uint32_t *number);

    // Deletes the intercepts file
    bool clear();

private:

    InterceptsHeader header;
    InterceptRecord record;
    RecordState state = RecordState::Empty;
    own_file_t file;            // On the card, or in the flash without it (open_own_file)
};


/***
 * Fixes header:
 * File type 1 byte
 * Number of fixes 4 bytes
 * Write mark 10 bytes: device 6, boot 4 (MarkedHeader, records.h)
 * Checksum 2 bytes
 */
class FixesHeader : public MarkedHeader<17> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType() {
        updateByte(0, FILE_TYPE_FIXES);
    }

    uint32_t getFixCount() const {
        return getInteger(1);
    }
    void setFixCount(const uint32_t count) {
        updateInteger(1, count);
    }

    // Every header saved carries the write mark of this boot
    void saveHeader() {
        markWrite();
        save();
    }
};

/***
 * Fix line, one position estimate per calculation pass:
 * Fix index 4 bytes
 * Number of inliers used 4 bytes
 * Location, earth-fixed geocentric, 3 doubles, 24 bytes
 * Checksum 2 bytes
 */
class FixRecord : public LineRecord<34, FixesHeader::bufferLength> {
public:

    uint32_t getFixIndex() const {
        return getInteger(0);
    }
    void setFixIndex(const uint32_t index) {
        updateInteger(0, index);
    }

    uint32_t getInlierCount() const {
        return getInteger(4);
    }
    void setInlierCount(const uint32_t count) {
        updateInteger(4, count);
    }

    Vector3D getLocation() const {
        return { .x = getDouble(8), .y = getDouble(16), .z = getDouble(24) };
    }
    void setLocation(const Vector3D &location) {
        updateDouble(8, location.x);
        updateDouble(16, location.y);
        updateDouble(24, location.z);
    }

    void saveFix() {
        save();
    }

protected:

    uint32_t getIndex() const override { return getFixIndex(); }
};


/*
 * The position estimates of a calculation, in order, to show the convergence. Recreated by every calculation.
 */
class FixList {
public:

    // Deletes any existing file and starts a new, empty one, left open; end() closes it
    bool create();
    void end();

    // Adds a fix; returns its index in number
    bool addFix(uint32_t inlierCount, const Vector3D &location, uint32_t *number);

    // Deletes the fixes file
    bool clear();

private:

    FixesHeader header;
    FixRecord record;
    RecordState state = RecordState::Empty;
    own_file_t file;            // On the card, or in the flash without it (open_own_file)
};


class ObservationList {
public:

    void begin();
    void end();

    uint32_t getObservationCount();
    bool getObservation(uint32_t number, observation_t *observation);
    bool setObservation(uint32_t number, const observation_t *observation);
    bool addObservation(const observation_t *observation, uint32_t *number = nullptr);
    // Removes an observation; the ones after it move up one number
    bool deleteObservation(uint32_t number);

    // Deletes the observations file; a new one is made on next use
    bool clear();

private:

    ObservationsHeader header;
    ObservationRecord record;
    RecordState state = RecordState::Empty;
    own_file_t file;            // On the card, or in the flash without it (open_own_file)

    void initialise();

    // Open the file if it is not open; returns whether it was opened here, and must be closed again by endLazily
    bool beginLazily();
    void endLazily(bool lazy);

    uint32_t wrapGetObservationCount();
    bool wrapGetObservation(uint32_t number, observation_t *observation);
    bool wrapSetObservation(uint32_t number, const observation_t *observation);
    bool wrapAddObservation(const observation_t *observation, uint32_t *number);
    bool wrapDeleteObservation(uint32_t number);
};


extern ObservationList observationList;
extern InterceptList interceptList;
extern FixList fixList;

#endif //NAVIPUTER_OBSERVATION_FILES_H
