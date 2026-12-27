#include "log_destination.h"
#include "persistence.h"
#include <fcntl.h>
#include <unistd.h>

static int logFile = -1;
static log_destination_t current = DEFAULT_LOG_DESTINATION;

static void close_log_file() {
    if (logFile >= 0) {
        close(logFile);
    }

    logFile = -1;
}

static log_writer_t writer_of(log_destination_t destination);

/*
 * A whole line is synced as it is written, so that what was logged before a crash or a power cut is on the card: the
 * card's file system records a file's new length only when it is synced. A write that fails sends the log to the
 * default from then on
 */
static void log_to_card(const char *text, const size_t length) {
    const ssize_t written = write(logFile, text, length);
    const bool lineEnds = length > 0 && text[length - 1] == '\n';
    const int synced = written == (ssize_t) length && lineEnds ? fsync(logFile) : 0;

    if (written == (ssize_t) length && synced == 0) {
        return;
    }

    close_log_file();
    current = DEFAULT_LOG_DESTINATION;
    log_writer() = writer_of(current);
    LOG_ERROR("ER0141", "The log file on the card, %s, could not be written: the log goes to %s from now on",
              LOG_FILE, log_destination_name(current));
}

static log_writer_t writer_of(const log_destination_t destination) {
    switch (destination) {
        case LOG_TO_CARD:
            return log_to_card;
        case LOG_TO_NOWHERE:
            return nullptr;
        default:
            return log_to_serial;
    }
}

static bool open_log_file() {
    // O_CREAT on a file that is there does not open it on the card: appended to as it is, or made
    const bool present = card_mounted() && file_exists(LOG_FILE);
    logFile = present ? open(LOG_FILE, O_WRONLY | O_APPEND)
                      : card_mounted() ? open(LOG_FILE, O_WRONLY | O_CREAT | O_EXCL, 0666) : -1;

    return logFile >= 0;
}

log_destination_t apply_log_destination() {
    const log_destination_t chosen = Persistence.getLogDestination();

    close_log_file();

    const bool cardOpened = chosen == LOG_TO_CARD && open_log_file();
    const bool cardMissing = chosen == LOG_TO_CARD && !cardOpened;

    current = cardMissing ? DEFAULT_LOG_DESTINATION : chosen;
    log_writer() = writer_of(current);

    if (cardMissing) {
        LOG_ERROR("ER0140", "The log was to go to the card, %s: no card, or the file could not be opened. It goes to "
                  "%s", LOG_FILE, log_destination_name(current));
    }

    LOG_STATUS("Logging to %s, boot %lu", log_destination_name(current), (unsigned long) current_write_mark().boot);
    return current;
}

log_destination_t choose_log_destination(const log_destination_t destination) {
    Persistence.setLogDestination(destination);
    save_persistence();

    return apply_log_destination();
}

bool clear_log_file() {
    close_log_file();
    const bool present = card_mounted() && file_exists(LOG_FILE);
    const bool removed = !present || unlink(LOG_FILE) == 0;
    apply_log_destination();

    if (!removed) {
        LOG_ERROR("ER0152", "The log file on the card, %s, could not be deleted", LOG_FILE);
        return false;
    }

    LOG_STATUS("The log file on the card cleared");
    return true;
}

log_destination_t current_log_destination() {
    return current;
}

const char *log_destination_name(const log_destination_t destination) {
    switch (destination) {
        case LOG_TO_CARD:
            return "SD";
        case LOG_TO_NOWHERE:
            return "None";
        default:
            return "Serial";
    }
}
