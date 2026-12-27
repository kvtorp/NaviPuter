//
// Where the log goes: Serial, a file on the card, or nowhere, as the navigator chooses (logging.h)
//

#ifndef NAVIPUTER_LOG_DESTINATION_H
#define NAVIPUTER_LOG_DESTINATION_H
#include "persistence_types.h"

// The card's log file, appended to from boot to boot; each boot that logs to it begins with a line of its own
static const char *LOG_FILE = "/sd/navi/log.txt";

/*
 * Sends the log where the persistence record says, from now on. The card without a card, or with a log file that
 * cannot be opened, is the default instead: Serial in a debug build, nowhere in a release. Returns where it goes
 */
log_destination_t apply_log_destination();

// The navigator's choice: saved, and applied. Returns where the log goes now, which is not the card without one
log_destination_t choose_log_destination(log_destination_t destination);

// Where the log goes now
log_destination_t current_log_destination();

/*
 * The card's log file deleted (the user, 2026-12-27, from the web view, after a question): closed first if the log goes
 * there, then made again empty by the destination applied anew. True if it is gone or was not there
 */
bool clear_log_file();

// "Serial", "SD" or "None"
const char *log_destination_name(log_destination_t destination);

#endif //NAVIPUTER_LOG_DESTINATION_H
