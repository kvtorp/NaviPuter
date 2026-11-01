//
// Created by kvtor on 26/09/2026.
//

#ifndef NAVIPUTER_PERSISTENCE_H
#define NAVIPUTER_PERSISTENCE_H
#include <Arduino.h>
#include <unistd.h>
#include <basic_types.h>

class UbxChecksum {
public:
    void reset();

    void update(const uint8_t *buffer, size_t length);

    void update(uint8_t b);

    bool check(uint8_t verify_A, uint8_t verify_B) const;

    uint8_t checkA = 0;
    uint8_t checkB = 0;
};


enum class RecordState : uint8_t { Empty, New, Updated, Synced, Corrupt};

template<size_t SIZE, size_t HEADER_SIZE>
class FileRecord {
public:
    virtual ~FileRecord() = default;

    explicit FileRecord(const int fd) {
        fileDescriptor = fd;
        state = RecordState::Empty;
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
            state = RecordState::Corrupt;
            return;
        }

        readNext();

        if (state != RecordState::Synced) {
            return;
        }

        if (position != getIndex()) {
            state = RecordState::Corrupt;
            return;
        }
    }

    void readNext() {
        size_t totalBytesRead = 0;

        if (state != RecordState::Empty) {
            Serial.println("Wrong state for read");
            return;
        }

        state = RecordState::Corrupt;

        while (totalBytesRead < bufferLength) {
            ssize_t readBytes = read(fileDescriptor, (buffer + totalBytesRead), bufferLength - totalBytesRead);

            if (readBytes <= 0) {
                Serial.println("File read error");
                return;
            }

            totalBytesRead = totalBytesRead + readBytes;
        }

        computeChecksum();

        if (!checksum.check(buffer[bufferLength - 2], buffer[bufferLength - 1])) {
            Serial.println("Checksum did not check");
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

    UbxChecksum checksum = UbxChecksum();
    int fileDescriptor;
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
    void setByte(const size_t index, const uint8_t b) { setField<uint8_t>(index, b); }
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

    off_t getFilePosition() const {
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
            return;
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
    explicit HeaderRecord(const int fd) : FileRecord<SIZE, 0>(fd) {
    }

    void read() {
        if (this->state != RecordState::Empty) {
            Serial.println("Wrong state for read");
            return;
        }

        if ( lseek(this->fileDescriptor, 0, SEEK_SET) != 0 ) {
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
public:
    explicit LineRecord(const int fd) : FileRecord<SIZE, HEADER_SIZE>(fd) {
    }

protected:
    uint32_t getIndex() override = 0;
};


#endif //NAVIPUTER_PERSISTENCE_H
