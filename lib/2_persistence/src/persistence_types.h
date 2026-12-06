//
// The definitions of the persistence record: what the navigator chooses that the code elsewhere names
//

#ifndef NAVIPUTER_PERSISTENCE_TYPES_H
#define NAVIPUTER_PERSISTENCE_TYPES_H
#include <stdint.h>

// Where the log goes (log_destination.h): the card's file appended to
typedef enum log_destination_t : uint8_t {
    LOG_TO_SERIAL = 0,
    LOG_TO_CARD = 1,
    LOG_TO_NOWHERE = 2,
    LOG_DESTINATIONS = 3
} log_destination_t;

// Until the navigator chooses, and when the card chosen is not there: Serial in a debug build, nothing in a release
#ifdef NAVIPUTER_RELEASE
constexpr log_destination_t DEFAULT_LOG_DESTINATION = LOG_TO_NOWHERE;
#else
constexpr log_destination_t DEFAULT_LOG_DESTINATION = LOG_TO_SERIAL;
#endif

#endif //NAVIPUTER_PERSISTENCE_TYPES_H
