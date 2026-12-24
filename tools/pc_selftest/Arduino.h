// The PC stand-in for the parts of Arduino.h that the calculations and the self test use, see tools/pc_selftest.py.
// Paths under /sd/ and /flash/ go to the copy of the card and the flash in PC_CARD, given on the command line,
// opened in binary mode
#pragma once

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <fcntl.h>
#include <io.h>
#include <unistd.h>
#include <sys/stat.h>
#include <new>
#include <chrono>
#include <string>

#ifndef PC_CARD
#error "PC_CARD, the folder holding the copies of the card's sd folder and the flash, must be defined"
#endif

#define RAD_TO_DEG 57.295779513082320876798154814105
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define PROGMEM

struct SerialStub {
    int printf(const char *format, ...) __attribute__((format(printf, 2, 3))) {
        va_list arguments;
        va_start(arguments, format);
        const int written = vprintf(format, arguments);
        va_end(arguments);
        return written;
    }

    void println(const char *text = "") { ::printf("%s\n", text); }
    void println(double value) { ::printf("%g\n", value); }
    void print(const char *text) { ::printf("%s", text); }
};

static SerialStub Serial __attribute__((unused));

// The chip: a made-up MAC address, the device id of the system store and the write mark
struct EspStub {
    uint64_t getEfuseMac() { return 0x0000A1B2C3D4E5F6ULL; }
};

static EspStub ESP __attribute__((unused));

inline unsigned long millis() {
    using namespace std::chrono;
    return (unsigned long) duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

inline unsigned long micros() {
    using namespace std::chrono;
    return (unsigned long) duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

// A path under /sd/, /flash/ or /ram (ram_files.h) in the copy of the card and the flash; any other as it is
inline const char *pc_path(const char *path, std::string *buffer) {
    if (strncmp(path, "/sd/", 4) != 0 && strncmp(path, "/flash/", 7) != 0 && strncmp(path, "/ram", 4) != 0) {
        return path;
    }

    *buffer = std::string(PC_CARD) + path;
    return buffer->c_str();
}

inline int pc_open(const char *path, int flags, int mode = 0666) {
    std::string buffer;
    return ::open(pc_path(path, &buffer), flags | O_BINARY, mode);
}

inline int pc_access(const char *path, int how) {
    std::string buffer;
    return ::access(pc_path(path, &buffer), how);
}

inline int pc_unlink(const char *path) {
    std::string buffer;
    return ::unlink(pc_path(path, &buffer));
}

inline int pc_mkdir(const char *path, int) {
    std::string buffer;
    return ::mkdir(pc_path(path, &buffer));
}

inline int pc_rmdir(const char *path) {
    std::string buffer;
    return ::rmdir(pc_path(path, &buffer));
}

inline int fsync(int fileDescriptor) {
    return _commit(fileDescriptor);
}

// After every system header, so that only the device's code is redirected
#define open pc_open
#define access pc_access
#define unlink pc_unlink
#define mkdir pc_mkdir
#define rmdir pc_rmdir
