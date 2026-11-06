//
// Created by kvtor on 26/09/2026.
//

#ifndef NAVIPUTER_PERSISTENCE_H
#define NAVIPUTER_PERSISTENCE_H
#include <Arduino.h>
#include <unistd.h>
#include <basic_types.h>

static const char *PERSISTENCE_FILE PROGMEM = "/sd/navi/persist.bin";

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
            Serial.println("Wrong state for read");
            return;
        }

        if ( lseek(fileDescriptor, position, SEEK_SET) != position ) {
            Serial.print("Could not go to position ");
            Serial.println(position);
            state = RecordState::Corrupt;
            return;
        }

        readNext();

        if (state != RecordState::Synced) {
            return;
        }

        if (index != getIndex()) {
            Serial.print("Index mismatch");
            state = RecordState::Corrupt;
            return;
        }
    }

    void readNext() {
        size_t totalBytesRead = 0;

        Serial.println("RN0");

        if (state != RecordState::Empty) {
            Serial.println("Wrong state for read");
            return;
        }
        Serial.println("RN1");

        state = RecordState::Corrupt;
        Serial.println("RN2");

        while (totalBytesRead < bufferLength) {
        Serial.println("RN3");
            ssize_t readBytes = read(fileDescriptor, (buffer + totalBytesRead), bufferLength - totalBytesRead);
            Serial.println("RN4");

            if (readBytes <= 0) {
                Serial.println("File read error");
                return;
            }
            Serial.println("RN5");

            totalBytesRead = totalBytesRead + readBytes;
        Serial.println("RN6");
        }

        Serial.println("RN7");
        computeChecksum();

        Serial.println("RN8");
        if (!checksum.check(buffer[bufferLength - 2], buffer[bufferLength - 1])) {
            Serial.println("Checksum did not check");
            return;
        }
        Serial.println("RN9");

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

    UbxChecksum checksum = UbxChecksum();
    int fileDescriptor = -1;
    uint8_t buffer[SIZE] = {};
    RecordState state = RecordState::Empty;

    template<typename T>
    T getField(size_t index) const {
        T result{};

        if (state == RecordState::Empty || state == RecordState::Corrupt) {
            Serial.println("Wrong state for getField");
            return result;
        }

        if (index + sizeof(T) + 2 > bufferLength) {
            Serial.println("Trying to read beyond end of buffer");
            return result;
        }

        memcpy(&result, buffer + index, sizeof(T));

        return result;
    }

    template<typename T>
    void setField(size_t index, const T value) {
        if (state != RecordState::Empty && state != RecordState::New) {
            Serial.println("Wrong state for setField");
            return;
        }

        if (index + sizeof(T) + 2 > bufferLength) {
            Serial.println("Trying to set value beyond end of buffer");
            return;
        }

        memcpy(buffer + index, &value, sizeof(T));

        state = RecordState::New;
    }

    template<typename T>
    void updateField(size_t index, const T value) {
        if (state != RecordState::New && state != RecordState::Updated && state != RecordState::Synced) {
            Serial.println("Wrong state for updateField");
            return;
        }

        if (index + sizeof(T) + 2 > bufferLength) {
            Serial.println("Trying to update value beyond end of buffer");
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
            Serial.println("Trying to read beyond end of buffer");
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
            Serial.println("Trying to set value beyond end of buffer");
            return;
        }

        setByte(index, i24 & 0xff);
        setByte(index + 1, (i24 >> 8) & 0xff);
        setByte(index + 2, (i24 >> 16) & 0xff);
    }

    void setString(const size_t index, const file_string s) {
        if (state != RecordState::Empty && state != RecordState::New) {
            Serial.println("Wrong state for setField");
            return;
        }

        if (index + FILE_STRING_LENGTH + 2 > bufferLength) {
            Serial.println("Trying to set value beyond end of buffer");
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
            Serial.println("Trying to update value beyond end of buffer");
            return;
        }

        updateByte(index, i24 & 0xff);
        updateByte(index + 1, (i24 >> 8) & 0xff);
        updateByte(index + 2, (i24 >> 16) & 0xff);
    }
    void updateString(size_t index, const file_string s) {
        if (state != RecordState::New && state != RecordState::Updated && state != RecordState::Synced) {
            Serial.println("Wrong state for updateField");
            return;
        }

        if (index + FILE_STRING_LENGTH + 2 > bufferLength) {
            Serial.println("Trying to update value beyond end of buffer");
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

    void save() {
        size_t totalBytesWritten = 0;

        if (state != RecordState::New && state != RecordState::Updated) {
            // Re-saving a saved record is not an error
            if ( state != RecordState::Synced ) {
                Serial.println("Wrong state for saving");
            }
            return;
        }

        computeChecksum();
        buffer[bufferLength - 2] = checksum.checkA;
        buffer[bufferLength - 1] = checksum.checkB;

        if ( lseek(fileDescriptor, getFilePosition(), SEEK_SET) != getFilePosition()) {
            Serial.println("File seek error");
            return;
        }



        while (totalBytesWritten < bufferLength) {
            ssize_t writtenBytes = write(fileDescriptor, buffer + totalBytesWritten, bufferLength - totalBytesWritten);

            if (writtenBytes <= 0) {
                Serial.println("File write error");
                return;
            }

            totalBytesWritten = totalBytesWritten + writtenBytes;
        }

        if ( fsync(fileDescriptor) != 0) {
            Serial.println("Sync ambiguous");
        }

        state = RecordState::Synced;
    }

    void computeChecksum() {
        Serial.println("CC0");
        checksum.reset();
        Serial.println("CC1");
        checksum.update(buffer, bufferLength - 2);
        Serial.println("CC2");
    }

};

template<size_t SIZE>
class HeaderRecord : public FileRecord<SIZE, 0> {
public:

    void read() {
        Serial.println("R0");
        if (this->state != RecordState::Empty) {
            Serial.println("Wrong state for read");
            return;
        }

        Serial.println("R1");

        if ( lseek(this->fileDescriptor, 0, SEEK_SET) != 0 ) {
        Serial.println("R2");
            this->state = RecordState::Corrupt;
            return;
        }

        Serial.println("R3");
        this->readNext();

        Serial.println("R4");
        if (this->state != RecordState::Synced) {
        Serial.println("R5");
            return;
        }
        Serial.println("R6");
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
        updateByte(0, 10);
    }

    uint16_t getVersion() const {
        return getShort(1);
    }
    void setVersion() {
        updateShort(1, 1);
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
 * Provenance 1 byte
 * Destination
 * Longitude 8 bytes
 * Latitude 8 bytes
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
 *
 *
 *
 * Checksum 2 bytes
 */

class PersistenceRecord : public LineRecord<87, PersistenceHeader::bufferLength> {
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

/**
 * Loxodromic data
 * Origin
 * Longitude 8 bytes
 * Latitude 8 bytes
 * Provenance 1 byte
 * Destination
 * Longitude 8 bytes
 * Latitude 8 bytes
 * Provenance 1 byte
 * */

    double getOriginLongitude() const {
        return getDouble(7);
    }
    void setOriginLongitude(double lon) {
        updateDouble(7, lon);
    }
    double getOriginLatitude() const {
        return getDouble(15);
    }
    void setOriginLatitude(double lat) {
        updateDouble(15, lat);
    }
    provenance_option getOriginProvenance() const {
        return provenance_option(getByte(23));
    }
    void setOriginProvenance(provenance_option provenance) {
        updateByte(23, provenance);
    }

    double getDestinationLongitude() const {
        return getDouble(24);
    }
    void setDestinationLongitude(double lon) {
        updateDouble(24, lon);
    }
    double getDestinationLatitude() const {
        return getDouble(32);
    }
    void setDestinationLatitude(double lat) {
        updateDouble(32, lat);
    }
    provenance_option getDestinationProvenance() const {
        return provenance_option(getByte(40));
    }
    void setDestinationProvenance(provenance_option provenance) {
        updateByte(40, provenance);
    }

    /**
     * Course 8 bytes
     * Provenance 1 byte
     * Distance 8 bytes
     * Provenance 1 byte
     * Speed 8 bytes
     * Provenance 1 byte
     * Duration 8 bytes
     * Provenance 1 byte
     * Odometer 8 bytes
     **/

    double getCourse() const {
        return getDouble(41);
    }
    void setCourse(double course) {
        updateDouble(41, course);
    }
    provenance_option getCourseProvenance() const {
        return provenance_option(getByte(49));
    }
    void setCourseProvenance(provenance_option provenance) {
        updateByte(49, provenance);
    }

    double getDistance() const {
        return getDouble(50);
    }
    void setDistance(double distance) {
        updateDouble(50, distance);
    }
    provenance_option getDistanceProvenance() const {
        return provenance_option(getByte(58));
    }
    void setDistanceProvenance(provenance_option provenance) {
        updateByte(58, provenance);
    }

    double getSpeed() const {
        return getDouble(59);
    }
    void setSpeed(double speed) {
        updateDouble(59, speed);
    }
    provenance_option getSpeedProvenance() const {
        return provenance_option(getByte(67));
    }
    void setSpeedProvenance(provenance_option provenance) {
        updateByte(67, provenance);
    }

    double getDuration() const {
        return getDouble(68);
    }
    void setDuration(double duration) {
        updateDouble(68, duration);
    }
    provenance_option getDurationProvenance() const {
        return provenance_option(getByte(76));
    }
    void setDurationProvenance(provenance_option provenance) {
        updateByte(76, provenance);
    }

    double getOdometer() const {
        return getDouble(77);
    }
    void setOdometer(double odo) {
        updateDouble(77, odo);
    }


protected:

    uint32_t getIndex() override { return 0; }
};

void setup_persistence();

extern PersistenceRecord Persistence;




#endif //NAVIPUTER_PERSISTENCE_H
