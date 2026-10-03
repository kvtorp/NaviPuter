//
// Created by kvtor on 09/09/2026.
//

#ifndef NAVIPUTER_BASIC_TYPES_H
#define NAVIPUTER_BASIC_TYPES_H

#include <SD.h>

typedef enum { PROVIDED,
               CALCULATED,
               NOT_SET } provenance_option;

typedef struct {
    double latitude;
    double longitude;
} position_coords;

typedef struct {
    position_coords position;
    provenance_option provenance;
} position_p;

typedef struct {
    double value;
    provenance_option provenance;
} scalar_p;

typedef struct {
    int value;
    provenance_option provenance;
} int_p;

typedef struct {
    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t day = 0;
    uint32_t hour = 0;
    uint32_t minute = 0;
    uint32_t second = 0;

    uint32_t julianDay = 0;
    double julianDate = 0;
    double julianDateFraction = 0;
    double chebyshevTime = 0;
} timepoint_t;



#endif //NAVIPUTER_BASIC_TYPES_H
