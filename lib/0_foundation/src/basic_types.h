//
// The definitions header of the foundation: the basic types every layer shares, see info/layering.md
//

#ifndef NAVIPUTER_BASIC_TYPES_H
#define NAVIPUTER_BASIC_TYPES_H

#include <stdint.h>

// In files, strings must be fixed-length to enable fixed-length records
// 16 is chosen because it fits the cardputer screen
// Is typable on the keyboard
// Can still hold a meaningful identifier
// Provides a nice upper bound on both index operations and memory usage
// Is a lovely round number at 2^2^2
// In memory, one more byte is needed for a nul terminator
constexpr uint32_t FILE_STRING_LENGTH = 16;

typedef enum : uint8_t {
    NOT_SET = 0,
    CALCULATED,
    PROVIDED
} provenance_option;

// The arithmetic on it is in vector.h
typedef struct {
    double x;
    double y;
    double z; } Vector3D;

// A position on earth held both ways, kept in step by the functions in geodesy.h that make one: geodetic latitude and
// longitude, and the location, the earth-fixed geocentric unit vector pointing out the same surface point on the WGS84
// ellipsoid. A location from an orthodromic calculation goes on to the next without a round trip through latitude and
// longitude. A zero location points out no surface point: the position is not set
typedef struct position_coords {
    // Degrees
    double latitude = 0;
    double longitude = 0;
    Vector3D location = {};
} position_coords;

typedef struct position_p {
    position_coords position = {};
    provenance_option provenance = NOT_SET;
} position_p;

typedef struct scalar_p {
    double value = 0;
    provenance_option provenance = NOT_SET;
} scalar_p;

typedef struct int_p {
    int32_t value = 0;
    provenance_option provenance = NOT_SET;
} int_p;

typedef struct file_string {
    char buffer[FILE_STRING_LENGTH + 1] = {};
} file_string;

static_assert(sizeof(file_string) == FILE_STRING_LENGTH + 1, "file_string must be payload + terminator");

typedef struct timepoint_t {
    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t day = 0;
    uint32_t hour = 0;
    uint32_t minute = 0;
    uint32_t second = 0;

    uint32_t julianDay = 0;
    double julianDate = 0;
    double julianDateFraction = 0; // Kept for easy computation of time-of-day
    double chebyshevTime = 0;
} timepoint_t;

enum class RecordState : uint8_t { Empty, New, Updated, Synced, Corrupt, OutOfBounds };

#endif //NAVIPUTER_BASIC_TYPES_H
