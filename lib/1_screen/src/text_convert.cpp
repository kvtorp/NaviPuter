//
// Text as the navigator types it and reads it: parsers for what is typed, and formats for what is shown
//

#include "screen.h"
#include <Regexp.h>


// -1 for -, S and W, 1 for N and E, and for nothing at all
static int get_sign(const char *buffer, const int len) {
    if (len == 0) {
        return 1;
    }

    switch (buffer[0]) {
        case '-':
        case 'S':
        case 'W':
            return -1;

        case 'N':
        case 'E':
            return 1;
    }

    return 0;
}

static double get_integer_part(const char *buffer, const int len) {
    int result = 0;

    for (int i = 0; i < len; i++) {
        result = 10 * result + (buffer[i] - '0');
    }

    return (double) result;
}

static uint32_t get_integer(const char *buffer, const int len) {
    uint32_t result = 0;

    for (int i = 0; i < len; i++) {
        result = 10 * result + (buffer[i] - '0');
    }

    return result;
}

static double get_fraction_part(const char *buffer, const int len) {
    double result = 0;

    for (int i = len - 1; i >= 0; i--) {
        result = (result + (buffer[i] - '0')) / 10.0;
    }

    return result;
}


/*
 * Every pattern ends in $: the whole text must match. Without it, 33.5S read as the decimal 33.5, north, the S
 * ignored.
 */
bool parse_coordinate(const char *text, double *degrees) {
    // The matcher wants a text it may write to
    char work[INPUT_MAX_LENGTH + 1] = {};
    strncpy(work, text, INPUT_MAX_LENGTH);

    MatchState ms;
    ms.Target(work, strlen(work));

    //  -66.666666 or 66.66666
    char matchResult = ms.Match("^(%-?)(%d+)%.(%d+)$");
    if (matchResult > 0) {
        *degrees = get_integer_part(ms.capture[1].init, ms.capture[1].len);
        *degrees += get_fraction_part(ms.capture[2].init, ms.capture[2].len);
        *degrees *= get_sign(ms.capture[0].init, ms.capture[0].len);

        return true;
    }

    //  66'40'S or 66'40'N
    matchResult = ms.Match("^(%d+)%'(%d+)%'([NSEW])$");
    if (matchResult > 0) {
        *degrees = get_integer_part(ms.capture[1].init, ms.capture[1].len);
        *degrees = *degrees / 60.0;
        *degrees += get_integer_part(ms.capture[0].init, ms.capture[0].len);
        *degrees *= get_sign(ms.capture[2].init, ms.capture[2].len);

        return true;
    }

    //  66'40.0'S or 66'40.0'N
    matchResult = ms.Match("^(%d+)%'(%d+)%.(%d+)%'([NSEW])$");
    if (matchResult > 0) {
        *degrees = get_fraction_part(ms.capture[2].init, ms.capture[2].len);
        *degrees += get_integer_part(ms.capture[1].init, ms.capture[1].len);
        *degrees = *degrees / 60.0;
        *degrees += get_integer_part(ms.capture[0].init, ms.capture[0].len);
        *degrees *= get_sign(ms.capture[3].init, ms.capture[3].len);

        return true;
    }

    //  66'40'0'S or 66'40'0'N
    matchResult = ms.Match("^(%d+)%'(%d+)%'(%d+)%'([NSEW])$");
    if (matchResult > 0) {
        *degrees = get_integer_part(ms.capture[2].init, ms.capture[2].len);
        *degrees = *degrees / 60.0;
        *degrees += get_integer_part(ms.capture[1].init, ms.capture[1].len);
        *degrees = *degrees / 60.0;
        *degrees += get_integer_part(ms.capture[0].init, ms.capture[0].len);
        *degrees *= get_sign(ms.capture[3].init, ms.capture[3].len);

        return true;
    }

    //  66'40'0.0'S or 66'40'0.0'N
    matchResult = ms.Match("^(%d+)%'(%d+)%'(%d+)%.(%d+)%'([NSEW])$");
    if (matchResult > 0) {
        *degrees = get_fraction_part(ms.capture[3].init, ms.capture[3].len);
        *degrees += get_integer_part(ms.capture[2].init, ms.capture[2].len);
        *degrees = *degrees / 60.0;
        *degrees += get_integer_part(ms.capture[1].init, ms.capture[1].len);
        *degrees = *degrees / 60.0;
        *degrees += get_integer_part(ms.capture[0].init, ms.capture[0].len);
        *degrees *= get_sign(ms.capture[4].init, ms.capture[4].len);

        return true;
    }

    return false;
}


static bool parse_digits(const char **cursor, double *value, int *count) {
    *value = 0;
    *count = 0;

    while (**cursor >= '0' && **cursor <= '9') {
        *value = *value * 10 + (**cursor - '0');
        (*cursor)++;
        (*count)++;
    }

    return *count > 0;
}

static double parse_fraction(const char **cursor) {
    // Exact for the digits a user can type: accumulate as an integer, divide once
    double numerator = 0;
    double denominator = 1;

    while (**cursor >= '0' && **cursor <= '9') {
        numerator = numerator * 10 + (**cursor - '0');
        denominator *= 10;
        (*cursor)++;
    }

    return numerator / denominator;
}

bool parse_altitude(const char *text, double *degrees) {
    const char *cursor = text;
    double whole = 0;
    int count = 0;

    const bool wholeParsed = parse_digits(&cursor, &whole, &count);

    if (!wholeParsed) {
        return false;
    }

    if (*cursor == '\0') {
        *degrees = whole;
        return true;
    }

    if (*cursor == '.') {
        cursor++;
        const double fraction = parse_fraction(&cursor);

        if (*cursor != '\0') {
            return false;
        }

        *degrees = whole + fraction;
        return true;
    }

    if (*cursor != '\'') {
        return false;
    }

    cursor++;

    double minutes = 0;

    const bool minutesParsed = parse_digits(&cursor, &minutes, &count);

    if (!minutesParsed) {
        return false;
    }

    if (*cursor == '.') {
        cursor++;
        minutes += parse_fraction(&cursor);
    }

    if (*cursor == '\'') {
        cursor++;
    }

    if (*cursor != '\0' || minutes >= 60) {
        return false;
    }

    *degrees = whole + minutes / 60;
    return true;
}


double parse_number(const char *text) {
    char *endpoint;

    return strtod(text, &endpoint);
}


bool parse_triple(const char *text, uint32_t *first, uint32_t *second, uint32_t *third) {
    // The matcher wants a text it may write to
    char work[INPUT_MAX_LENGTH + 1] = {};
    strncpy(work, text, INPUT_MAX_LENGTH);

    MatchState ms;
    ms.Target(work, strlen(work));

    //  12-34-56
    const char matchResult = ms.Match("^(%d+)%-(%d+)%-(%d+)$");

    if (matchResult <= 0) {
        return false;
    }

    *first = get_integer(ms.capture[0].init, ms.capture[0].len);
    *second = get_integer(ms.capture[1].init, ms.capture[1].len);
    *third = get_integer(ms.capture[2].init, ms.capture[2].len);

    return true;
}


// Degrees, minutes and tenths of a minute, rounded to the tenth
static void split_angle(double angle, int *degrees, int *minutes, int *tenths) {
    *degrees = angle;
    angle = 60.0 * (angle - *degrees) + 0.05;

    *minutes = angle;
    angle = 10.0 * (angle - *minutes);

    // Rounding might have pushed the minutes to a full degree
    if (*minutes > 59) {
        *degrees += 1;
        *minutes -= 60;
    }

    *tenths = angle;
}

void format_position(char *text, const size_t size, const position_coords &position) {
    const char latitudeHemisphere = position.latitude < 0 ? 'S' : 'N';
    const char longitudeHemisphere = position.longitude < 0 ? 'W' : 'E';
    int latitudeDegrees = 0;
    int latitudeMinutes = 0;
    int latitudeTenths = 0;
    int longitudeDegrees = 0;
    int longitudeMinutes = 0;
    int longitudeTenths = 0;

    split_angle(fabs(position.latitude), &latitudeDegrees, &latitudeMinutes, &latitudeTenths);
    split_angle(fabs(position.longitude), &longitudeDegrees, &longitudeMinutes, &longitudeTenths);

    snprintf(text, size, "%02d°%02d.%01d' %c\n%03d°%02d.%01d' %c",
             latitudeDegrees, latitudeMinutes, latitudeTenths, latitudeHemisphere,
             longitudeDegrees, longitudeMinutes, longitudeTenths, longitudeHemisphere);
}
