//
// Created by kvtor on 26/09/2026.
//

#ifndef NAVIPUTER_PERSISTENCE_H
#define NAVIPUTER_PERSISTENCE_H
#include <Arduino.h>
#include <basic_types.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

class UbxChecksum {
public:
    void reset();
    void update(const uint8_t *buffer, size_t length);
    void update(uint8_t b);
    bool check(uint8_t verify_A, uint8_t verify_B) const;

    uint8_t checkA = 0;
    uint8_t checkB = 0;
};


constexpr int CHEBYSHEV_DEGREE = 7;

template<size_t SIZE, size_t HEADER_SIZE>
class FileRecord {
public:
    bool read(File &f, uint32_t index)
    {
        return
            f.seek(headerLength + index * bufferLength) &&
            read(f);
    }

    bool read(int fd, const uint32_t index)
    {
        return
            lseek(fd, headerLength + index * bufferLength, SEEK_SET) &&
            read(fd);
    }

    bool read(File &f) {
        size_t totalBytesRead = 0;

        while (totalBytesRead < bufferLength) {
            size_t readBytes = f.read((buffer + totalBytesRead), bufferLength - totalBytesRead);

            if (readBytes == 0 || readBytes == static_cast<size_t>(-1)) {
                Serial.println("File read error");
                return false;
            }

            totalBytesRead = totalBytesRead + readBytes;
        }

        checksum.reset();
        checksum.update(buffer, bufferLength - 2);

        bool checksumChecks = checksum.check(buffer[bufferLength - 2], buffer[bufferLength - 1]);

        if (!checksumChecks) {
            Serial.println("Checksum did not check");
        }

        return checksumChecks;
    }

    bool read(int fd) {
        size_t totalBytesRead = 0;

        while (totalBytesRead < bufferLength) {
            ssize_t readBytes = read(fd, (buffer + totalBytesRead), bufferLength - totalBytesRead);

            if (readBytes == 0) {
                Serial.println("File read error");
                return false;
            }

            totalBytesRead = totalBytesRead + readBytes;
        }

        checksum.reset();
        checksum.update(buffer, bufferLength - 2);

        const bool checksumChecks = checksum.check(buffer[bufferLength - 2], buffer[bufferLength - 1]);

        if (!checksumChecks) {
            Serial.println("Checksum did not check");
        }

        return checksumChecks;
    }

    void save(const int fd)
    {
        const size_t position = getIndex() * bufferLength + headerLength;

        checksum.reset();
        checksum.update(buffer, bufferLength - 2);
        setField(bufferLength - 2, checksum.checkA);
        setField(bufferLength - 1, checksum.checkB);

        lseek(fd, (int) position, SEEK_SET);
        write(fd, buffer, bufferLength);
        fsync(fd);
    }

    static constexpr size_t bufferLength = SIZE;
    static constexpr size_t headerLength = HEADER_SIZE;
    uint8_t buffer[SIZE] = {};

protected:
    UbxChecksum checksum = UbxChecksum();

    template<typename T>
    T getField(size_t index) const {
        T result{};
        if (index + sizeof(T) + 2 <= bufferLength)
            memcpy(&result, buffer + index, sizeof(T));
        return result;
    }

    template<typename T>
    void setField(size_t index, const T value) const {
        T result{};
        if (index + sizeof(T) + 2 <= bufferLength)
            memcpy(buffer + index, &value, sizeof(T));
    }

    // Default implementation, works for header records
    uint32_t getIndex() {
        return 0;
    }

    float getFloat(const size_t index) const { return getField<float>(index); }
    double getDouble(const size_t index) const { return getField<double>(index); }
    uint8_t getByte(const size_t index) const { return getField<uint8_t>(index); }
    uint16_t getShort(const size_t index) const { return getField<uint16_t>(index); }
    uint32_t getInteger(const size_t index) const { return getField<uint32_t>(index); }
    uint32_t get24BitInteger(const size_t index) const
    {
        return getByte(index) + (getByte(index) << 8) + (getByte(index) << 16);
    }

    uint32_t getFilePosition() {

    }
};




#endif //NAVIPUTER_PERSISTENCE_H
