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
 *     01 persistence        (2_persistence, records.h)
 *     02 indexing           (2_index)
 *     03 astro persistence  (ephemeris_files, observation_files, result_log, body_index)
 *     04 astro calculations (stars_calc.cpp, stars_fix.cpp)
 *     05 astro UI           (3_astro_ui, and the astronomy diagnostics in stars_test.cpp)
 *     06 screen and menus   (1_screen, 3_menu)
 *     07 startup            (main.cpp)
 *     08 navigation         (2_navigation, 3_nav_ui)
 *     09 device UI          (3_device_ui)
 *     10 self test          (the *_test.cpp of every layer; the older astronomy diagnostics keep their 05 codes)
 *     11 data files         (1_data_files)
 *     12 system store       (2_system)
 *
 * Codes are never reused; a deleted message leaves a hole in the sequence.
 * Both take printf style formats; the format must be a string literal. Named LOG_ so as not to clash with the
 * ERROR states of the almanac and observation state machines.
 */

/*
 * LOG_ENABLED 0 silences both macros: the call is compiled out, formatting included, but the arguments are still
 * checked. For measuring what logging costs; logging to serial or SD, as chosen by the user, is a later task.
 */
#ifndef LOG_ENABLED
#define LOG_ENABLED 1
#endif

#define LOG_STATUS(format, ...)                                                            \
    do {                                                                                   \
        if (LOG_ENABLED) {                                                                 \
            Serial.printf("STATUS " format "\n", ##__VA_ARGS__);                           \
        }                                                                                  \
    } while (0)

#define LOG_ERROR(code, format, ...)                                                       \
    do {                                                                                   \
        static_assert(sizeof(code) == 7 && (code)[0] == 'E' && (code)[1] == 'R',           \
                      "Error codes are ER followed by four digits");                       \
        if (LOG_ENABLED) {                                                                 \
            Serial.printf(code " " format "\n", ##__VA_ARGS__);                            \
        }                                                                                  \
    } while (0)

#endif //NAVIPUTER_LOGGING_H
