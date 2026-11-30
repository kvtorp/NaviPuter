//
// Created by kvtor on 26/09/2026.
//

#ifndef NAVIPUTER_PERSISTENCE_H
#define NAVIPUTER_PERSISTENCE_H
#include <Arduino.h>
#include <unistd.h>
#include <basic_types.h>
#include <geodesy.h>
#include <logging.h>

static const char *PERSISTENCE_FILE PROGMEM = "/sd/navi/persist.bin";

// File types, stored in the first byte of every file header
constexpr uint8_t FILE_TYPE_SOLAR_EPHEMERIS = 1;
constexpr uint8_t FILE_TYPE_STAR_CATALOGUE = 2;
constexpr uint8_t FILE_TYPE_STAR_POSITIONS = 3;
constexpr uint8_t FILE_TYPE_SOLAR_CATALOGUE = 4;
constexpr uint8_t FILE_TYPE_PERSISTENCE = 10;
constexpr uint8_t FILE_TYPE_OBSERVATIONS = 11;
constexpr uint8_t FILE_TYPE_INTERCEPTS = 12;
constexpr uint8_t FILE_TYPE_FIXES = 13;
constexpr uint8_t FILE_TYPE_RESULTS = 14;
constexpr uint8_t FILE_TYPE_RESULT_OBSERVATIONS = 15;
constexpr uint8_t FILE_TYPE_RESULT_INTERCEPTS = 16;
constexpr uint8_t FILE_TYPE_INDEX = 100;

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
    }

    RecordState getState() const {
        return state;
    }

    void readAt(const uint32_t index) {
        size_t position = headerLength + index * bufferLength;

        if (state != RecordState::Empty) {
            LOG_ERROR("ER0101", "Wrong state for readAt");
            return;
        }

        const off_t foundPosition = lseek(fileDescriptor, position, SEEK_SET);

        if (foundPosition != position) {
            LOG_ERROR("ER0102", "Could not go to position %lu", (unsigned long) position);
            state = RecordState::Corrupt;
            return;
        }

        readNext();

        if (state != RecordState::Synced) {
            return;
        }

        if (index != getIndex()) {
            LOG_ERROR("ER0103", "Index mismatch");
            state = RecordState::Corrupt;
            return;
        }
    }

    void readNext() {
        size_t totalBytesRead = 0;

        if (state != RecordState::Empty) {
            LOG_ERROR("ER0104", "Wrong state for readNext");
            return;
        }

        state = RecordState::Corrupt;

        while (totalBytesRead < bufferLength) {
            ssize_t readBytes = read(fileDescriptor, (buffer + totalBytesRead), bufferLength - totalBytesRead);

            if (readBytes <= 0) {
                LOG_ERROR("ER0105", "File read error");
                return;
            }

            totalBytesRead = totalBytesRead + readBytes;
        }

        computeChecksum();

        if (!checksum.check(buffer[bufferLength - 2], buffer[bufferLength - 1])) {
            LOG_ERROR("ER0106", "Checksum did not check");
            return;
        }

        state = RecordState::Synced;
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
            Serial.println("Wrong state for setField");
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
            Serial.println("Wrong state for updateField");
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
    file_string getString(const size_t index) {
        file_string result;

        memset(&result, 0, FILE_STRING_LENGTH + 1);
        memcpy(&result, buffer + index, FILE_STRING_LENGTH);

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

    off_t getFilePosition() {
        const size_t position = getIndex() * bufferLength + headerLength;

        return position;
    }

    virtual uint32_t getIndex() = 0;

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

        const off_t foundPosition = lseek(fileDescriptor, getFilePosition(), SEEK_SET);

        if (foundPosition != getFilePosition()) {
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

        state = RecordState::Synced;
    }

    void computeChecksum() {
        checksum.reset();
        checksum.update(buffer, bufferLength - 2);
    }

};

template<size_t SIZE>
class HeaderRecord : public FileRecord<SIZE, 0> {
public:

    void read() {
        if (this->state != RecordState::Empty) {
            LOG_ERROR("ER0122", "Wrong state for header read");
            return;
        }

        const off_t foundPosition = lseek(this->fileDescriptor, 0, SEEK_SET);

        if (foundPosition != 0) {
            this->state = RecordState::Corrupt;
            return;
        }

        this->readNext();

        if (this->state != RecordState::Synced) {
            return;
        }
    }

protected:
    uint32_t getIndex() override { return 0; }
};

template<size_t SIZE, size_t HEADER_SIZE>
class LineRecord : public FileRecord<SIZE, HEADER_SIZE> {

protected:
    uint32_t getIndex() override = 0;
};

/***
 * Header:
 * File type 1 byte
 * Version 2 bytes
 * Checksum 2 bytes
 */

class PersistenceHeader : public HeaderRecord<5> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType() {
        updateByte(0, FILE_TYPE_PERSISTENCE);
    }

    uint16_t getVersion() const {
        return getShort(1);
    }
    // 2: origin and destination with their locations
    void setVersion() {
        updateShort(1, 2);
    }

    void saveHeader() {
        save();
    }
};

/***
 * Record (singular):
 * Time
 * Hour 1 byte
 * Minute 1 byte
 * Second 1 byte
 * Date
 * Year 2 bytes
 * Month 1 byte
 * Day 1 byte
 *
 * Loxodromic data
 * Origin
 * Longitude 8 bytes
 * Latitude 8 bytes
 * Location x, y, z 8 bytes each, earth-fixed geocentric
 * Provenance 1 byte
 * Destination
 * Longitude 8 bytes
 * Latitude 8 bytes
 * Location x, y, z 8 bytes each, earth-fixed geocentric
 * Provenance 1 byte
 * Course 8 bytes
 * Provenance 1 byte
 * Distance 8 bytes
 * Provenance 1 byte
 * Speed 8 bytes
 * Provenance 1 byte
 * Duration 8 bytes
 * Provenance 1 byte
 * Odometer 8 bytes
 *
 * Settings
 * Height of eye 8 bytes, meters
 * Shape ratio threshold 8 bytes, CEP75 / CEP50 above which a fix has a heavy tail
 *
 * Checksum 2 bytes
 *
 * A file of an older, shorter record does not read, and is replaced by a new one with the defaults
 */

// Starting point only, to be calibrated: a normal cluster gives 1.41 (circular) to 1.71 (along a line)
constexpr double DEFAULT_SHAPE_RATIO_THRESHOLD = 2.0;

class PersistenceRecord : public LineRecord<151, PersistenceHeader::bufferLength> {
public:

    void saveRecord() {
        save();

    }

    uint8_t getHour() const {
        return getByte(0);
    }
    void setHour(uint8_t hour) {
        updateByte(0, hour);
    }

    uint8_t getMinute() const {
        return getByte(1);
    }
    void setMinute(uint8_t minute) {
        updateByte(1, minute);
    }

    uint8_t getSecond() const {
        return getByte(2);
    }
    void setSecond(uint8_t second) {
        updateByte(2, second);
    }

    uint16_t getYear() const {
        return getShort(3);
    }
    void setYear(uint16_t year) {
        updateShort(3, year);
    }

    uint8_t getMonth() const {
        return getByte(5);
    }
    void setMonth(uint8_t month) {
        updateByte(5, month);
    }

    uint8_t getDay() const {
        return getByte(6);
    }
    void setDay(uint8_t day) {
        updateByte(6, day);
    }

    /*
     * Loxodromic data
     * The record is where these are kept: they are read from it when needed, and the record is saved with
     * save_persistence() after a change. A position is kept both ways, latitude and longitude and the location, and
     * reads back exactly as it was set: a setter takes one way and computes the other.
     */

    position_p getOrigin() const {
        return getPlace(ORIGIN);
    }
    void setOriginLatLon(const double latitude, const double longitude, const provenance_option provenance) {
        setPlace(ORIGIN, position_at_lat_lon(latitude, longitude), provenance);
    }
    void setOriginLocation(const Vector3D &location, const provenance_option provenance) {
        setPlace(ORIGIN, position_at_location(location), provenance);
    }
    void clearOrigin() {
        setPlace(ORIGIN, position_coords{}, NOT_SET);
    }

    position_p getDestination() const {
        return getPlace(DESTINATION);
    }
    void setDestinationLatLon(const double latitude, const double longitude, const provenance_option provenance) {
        setPlace(DESTINATION, position_at_lat_lon(latitude, longitude), provenance);
    }
    void setDestinationLocation(const Vector3D &location, const provenance_option provenance) {
        setPlace(DESTINATION, position_at_location(location), provenance);
    }
    void clearDestination() {
        setPlace(DESTINATION, position_coords{}, NOT_SET);
    }

    // Degrees, kept in [0, 360)
    scalar_p getCourse() const {
        return getScalar(COURSE);
    }
    void setCourse(const double course, const provenance_option provenance) {
        setScalar(COURSE, normalise_course(course), provenance);
    }
    void clearCourse() {
        setScalar(COURSE, 0, NOT_SET);
    }

    // nm
    scalar_p getDistance() const {
        return getScalar(DISTANCE);
    }
    void setDistance(const double distance, const provenance_option provenance) {
        setScalar(DISTANCE, distance, provenance);
    }
    void clearDistance() {
        setScalar(DISTANCE, 0, NOT_SET);
    }

    // Knots
    scalar_p getSpeed() const {
        return getScalar(SPEED);
    }
    void setSpeed(const double speed, const provenance_option provenance) {
        setScalar(SPEED, speed, provenance);
    }
    void clearSpeed() {
        setScalar(SPEED, 0, NOT_SET);
    }

    // Hours
    scalar_p getDuration() const {
        return getScalar(DURATION);
    }
    void setDuration(const double duration, const provenance_option provenance) {
        setScalar(DURATION, duration, provenance);
    }
    void clearDuration() {
        setScalar(DURATION, 0, NOT_SET);
    }

    double getOdometer() const {
        return getDouble(125);
    }
    void setOdometer(double odo) {
        updateDouble(125, odo);
    }

    // Settings

    double getHeightOfEye() const {
        return getDouble(133);
    }
    void setHeightOfEye(double meters) {
        updateDouble(133, meters);
    }

    double getShapeRatioThreshold() const {
        return getDouble(141);
    }
    void setShapeRatioThreshold(double ratio) {
        updateDouble(141, ratio);
    }


protected:

    uint32_t getIndex() override { return 0; }

private:

    // Offsets of the origin and destination, and of the fields within each: longitude, latitude, location, provenance
    static constexpr size_t ORIGIN = 7;
    static constexpr size_t DESTINATION = 48;
    static constexpr size_t PLACE_LONGITUDE = 0;
    static constexpr size_t PLACE_LATITUDE = 8;
    static constexpr size_t PLACE_LOCATION = 16;
    static constexpr size_t PLACE_PROVENANCE = 40;

    // Offsets of the scalars with a provenance, each a value and its provenance
    static constexpr size_t COURSE = 89;
    static constexpr size_t DISTANCE = 98;
    static constexpr size_t SPEED = 107;
    static constexpr size_t DURATION = 116;
    static constexpr size_t SCALAR_PROVENANCE = 8;

    position_p getPlace(const size_t offset) const {
        position_p place;
        place.position.longitude = getDouble(offset + PLACE_LONGITUDE);
        place.position.latitude = getDouble(offset + PLACE_LATITUDE);
        place.position.location = getField<Vector3D>(offset + PLACE_LOCATION);
        place.provenance = provenance_option(getByte(offset + PLACE_PROVENANCE));

        return place;
    }

    void setPlace(const size_t offset, const position_coords &position, const provenance_option provenance) {
        updateDouble(offset + PLACE_LONGITUDE, position.longitude);
        updateDouble(offset + PLACE_LATITUDE, position.latitude);
        updateField<Vector3D>(offset + PLACE_LOCATION, position.location);
        updateByte(offset + PLACE_PROVENANCE, provenance);
    }

    scalar_p getScalar(const size_t offset) const {
        scalar_p scalar;
        scalar.value = getDouble(offset);
        scalar.provenance = provenance_option(getByte(offset + SCALAR_PROVENANCE));

        return scalar;
    }

    void setScalar(const size_t offset, const double value, const provenance_option provenance) {
        updateDouble(offset, value);
        updateByte(offset + SCALAR_PROVENANCE, provenance);
    }
};

void setup_persistence();

// Saves the record after its setters have changed it. False if it could not be saved: the change then holds until a
// restart
bool save_persistence();

extern PersistenceRecord Persistence;






#endif //NAVIPUTER_PERSISTENCE_H
