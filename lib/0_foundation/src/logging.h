//
// Logging of status and error messages, to Serial, the card, or nowhere
//

#ifndef NAVIPUTER_LOGGING_H
#define NAVIPUTER_LOGGING_H

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>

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
 *     13 own files          (3_file_check, own_files.cpp)
 *     14 astro persistence, continued (result_log, body_index: the codes of 03 being used up)
 *     15 waypoints          (2_waypoints)
 *     16 routes             (2_routes, 3_routes, routes_ui.cpp)
 *     17 serial files       (1_serial_files, development only)
 *     18 collections        (3_collections, lights_ui.cpp)
 *     19 magnetic           (2_magnetic, the variation and the compass)
 *     20 web view           (1_web_server, web_ui.cpp: the access point, the server, the page)
 *
 * Codes are never reused; a deleted message leaves a hole in the sequence.
 * Both take printf style formats; the format must be a string literal. Named LOG_ so as not to clash with the
 * ERROR states of the almanac and observation state machines.
 */

/*
 * LOG_ENABLED 0 silences both macros: the call is compiled out, formatting included, but the arguments are still
 * checked. For measuring what logging costs.
 */
#ifndef LOG_ENABLED
#define LOG_ENABLED 1
#endif

/*
 * Where the log goes, the navigator's choice (Device > Maintenance > Logging): a writer that takes each piece of text
 * as it is formatted, a line or part of one. nullptr is no log at all. Until the choice is read at startup, and when
 * the card it names is not there: Serial in a debug build, nothing in a release (log_destination.h)
 */
typedef void (*log_writer_t)(const char *text, size_t length);

inline void log_to_serial(const char *text, size_t) {
    Serial.print(text);
}

inline log_writer_t &log_writer() {
#ifdef NAVIPUTER_RELEASE
    static log_writer_t writer = nullptr;
#else
    static log_writer_t writer = log_to_serial;
#endif
    return writer;
}

// The longest piece of text written at once; a longer one is cut there
constexpr size_t LOG_PIECE_LENGTH = 320;

// Every line of the log, the macros' and the self test's and the dumps', goes through here
inline void log_text(const char *format, ...) __attribute__((format(printf, 1, 2)));

inline void log_text(const char *format, ...) {
    const log_writer_t writer = log_writer();

    if (writer == nullptr) {
        return;
    }

    char text[LOG_PIECE_LENGTH];
    va_list arguments;
    va_start(arguments, format);
    const int length = vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    if (length <= 0) {
        return;
    }

    writer(text, (size_t) length < sizeof(text) ? (size_t) length : sizeof(text) - 1);
}

#define LOG_STATUS(format, ...)                                                        \
    do {                                                                               \
        if (LOG_ENABLED) {                                                             \
            log_text("STATUS " format "\n", ##__VA_ARGS__);                          \
        }                                                                              \
    } while (0)

#define LOG_ERROR(code, format, ...)                                                   \
    do {                                                                               \
        static_assert(sizeof(code) == 7 && (code)[0] == 'E' && (code)[1] == 'R',       \
                      "Error codes are ER followed by four digits");                   \
        if (LOG_ENABLED) {                                                             \
            log_text(code " " format "\n", ##__VA_ARGS__);                           \
        }                                                                              \
    } while (0)

#endif //NAVIPUTER_LOGGING_H
