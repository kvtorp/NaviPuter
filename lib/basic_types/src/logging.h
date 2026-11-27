//
// Serial logging for status and error messages
//

#ifndef NAVIPUTER_LOGGING_H
#define NAVIPUTER_LOGGING_H

#include <Arduino.h>

/*
 * LOG_STATUS: what the device is doing, on the positive branch. Gives the context leading up to an error.
 * LOG_ERROR: an error situation was detected. Every call carries a unique code, ERmmnn, so the message in the log
 * can be found in the code by searching for the code.
 *     mm = module, nn = sequence within the module
 *
 *     01 persistence        (persistence.h, persistence.cpp)
 *     02 indexing           (index.h, index.cpp)
 *     03 astro persistence  (stars_persistence.h, stars_persistence.cpp)
 *     04 astro calculations (stars_calc.cpp)
 *     05 astro UI           (stars_ui.cpp)
 *     06 screen and menus   (screen.cpp)
 *     07 startup            (main.cpp)
 *
 * Codes are never reused; a deleted message leaves a hole in the sequence.
 * Both take printf style formats; the format must be a string literal. Named LOG_ so as not to clash with the
 * ERROR states of the almanac and observation state machines.
 */

#define LOG_STATUS(format, ...) Serial.printf("STATUS " format "\n", ##__VA_ARGS__)

#define LOG_ERROR(code, format, ...)                                                       \
    do {                                                                                   \
        static_assert(sizeof(code) == 7 && (code)[0] == 'E' && (code)[1] == 'R',           \
                      "Error codes are ER followed by four digits");                       \
        Serial.printf(code " " format "\n", ##__VA_ARGS__);                                \
    } while (0)

#endif //NAVIPUTER_LOGGING_H
