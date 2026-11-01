//
// Created by kvtor on 09/09/2026.
//

#ifndef NAVIPUTER_BASIC_TYPES_H
#define NAVIPUTER_BASIC_TYPES_H

#include <stdint.h>

constexpr double LIGHTSPEED = 299792.458; // km/s
constexpr int CHEBYSHEV_DEGREE = 7; // Remember that a degree-N polynomial needs N+1 coefficients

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

typedef struct position_coords {
    // Degrees
    double latitude = 0;
    double longitude = 0;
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



#endif //NAVIPUTER_BASIC_TYPES_H
