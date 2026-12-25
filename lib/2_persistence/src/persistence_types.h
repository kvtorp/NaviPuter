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

// How Plan > Execute shows the plan: a list of the bodies in their order, or the planisphere, where the plan has
// its time and place
typedef enum plan_view_t : uint8_t {
    PLAN_VIEW_LIST = 0,
    PLAN_VIEW_PLANISPHERE = 1,
    PLAN_VIEWS = 2
} plan_view_t;

// How headings are shown and typed (info/magnetic.md): true; magnetic, by the variation of the place they are steered
// from; or compass, by the deviation curve as well. They are kept true either way
typedef enum heading_reference_t : uint8_t {
    HEADING_TRUE = 0,
    HEADING_MAGNETIC = 1,
    HEADING_COMPASS = 2,
    HEADING_REFERENCES = 3
} heading_reference_t;

#endif //NAVIPUTER_PERSISTENCE_TYPES_H
