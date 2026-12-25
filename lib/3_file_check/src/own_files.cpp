//
// The device's own files on the card and in the flash (info/file-hardening.md), each kept by its storage class
// (file_storage, generated from NaviFication). The low-loss and disposable files live on the card, and in the flash only
// without it: when the card comes back, the flash's copy is deleted, or, for a low-loss file newer there, kept apart
// until the navigator chooses. The result log, the history, is kept on the card in as many copies as the masters, the
// copies repaired from each other line by line, and the results written without the card added to them. The copies of
// one file share their layout and every line's place, so a line is read from one, its checksum checked, and saved at
// the same place in the other.
//

#include "file_check.h"
#include <persistence.h>
#include <observation_files.h>
#include <observation_plan.h>
#include <lunar_distance.h>
#include <result_log.h>
#include <waypoints.h>
#include <routes.h>
#include <waypoint_library.h>
#include <compass_log.h>
#include <logging.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>

// The device's own files kept in one copy: their paths in the navigator's set and the self test's, and their header
// and record sizes
static const own_file_info_t OWN_FILES[] = {
    { "Persistence", FILE_TYPE_PERSISTENCE, { PERSISTENCE_FILE, PERSISTENCE_FILE },
      PersistenceHeader::bufferLength, PersistenceRecord::bufferLength },
    { "Observations", FILE_TYPE_OBSERVATIONS, ASTRO_OBSERVATIONS,
      ObservationsHeader::bufferLength, ObservationRecord::bufferLength },
    { "Intercepts", FILE_TYPE_INTERCEPTS, ASTRO_INTERCEPTS,
      InterceptsHeader::bufferLength, InterceptRecord::bufferLength },
    { "Fixes", FILE_TYPE_FIXES, ASTRO_FIXES, FixesHeader::bufferLength, FixRecord::bufferLength },
    { "Observation plan", FILE_TYPE_OBSERVATION_PLAN, OBSERVATION_PLAN, ObservationPlanHeader::bufferLength,
      ObservationPlanRecord::bufferLength },
    { "Lunar plan", FILE_TYPE_LUNAR_PLAN, LUNAR_PLAN, LunarPlanHeader::bufferLength, LunarPlanRecord::bufferLength },
};

static constexpr size_t OWN_FILE_COUNT = sizeof(OWN_FILES) / sizeof(OWN_FILES[0]);

// The result log's three files, in the order of a ResultLog. paths holds the file's name, the same at every place
static const own_file_info_t HISTORY_FILES[] = {
    { "Results", FILE_TYPE_RESULTS, { FILE_NAME_RESULTS, FILE_NAME_RESULTS },
      ArchiveHeader::bufferLength, ResultRecord::bufferLength },
    { "Result observations", FILE_TYPE_RESULT_OBSERVATIONS,
      { FILE_NAME_RESULT_OBSERVATIONS, FILE_NAME_RESULT_OBSERVATIONS },
      ArchiveHeader::bufferLength, ResultObservationRecord::bufferLength },
    { "Result intercepts", FILE_TYPE_RESULT_INTERCEPTS, { FILE_NAME_RESULT_INTERCEPTS, FILE_NAME_RESULT_INTERCEPTS },
      ArchiveHeader::bufferLength, ResultInterceptRecord::bufferLength },
    { "Time log", FILE_TYPE_TIME_LOG, { FILE_NAME_TIME_LOG, FILE_NAME_TIME_LOG },
      ArchiveHeader::bufferLength, TimeRecord::bufferLength },
};

static constexpr size_t HISTORY_FILE_COUNT = sizeof(HISTORY_FILES) / sizeof(HISTORY_FILES[0]);

// The history's files before it are the result log's, which point into each other and so start over together; the time
// log stands alone, and is not kept with the last result
static constexpr size_t TIME_LOG_FILE = 3;
static_assert(HISTORY_FILE_COUNT == TIME_LOG_FILE + 1, "the time log is the history's fourth file, and its last");

static bool kept_at(const size_t n, const uint8_t place) {
    return n != TIME_LOG_FILE || time_log_place(place);
}

// The files kept on both media, the high-loss ones
static const own_file_info_t HIGH_LOSS_FILES[] = {
    { "Waypoints", FILE_TYPE_WAYPOINTS, MAIN_WAYPOINTS, WaypointsHeader::bufferLength, WaypointRecord::bufferLength },
    { "Routes", FILE_TYPE_ROUTES, MAIN_ROUTES, RoutesHeader::bufferLength, RouteRecord::bufferLength },
    { "Compass log", FILE_TYPE_COMPASS_LOG, COMPASS_LOG, CompassLogHeader::bufferLength, CompassRecord::bufferLength },
};

static constexpr size_t HIGH_LOSS_COUNT = sizeof(HIGH_LOSS_FILES) / sizeof(HIGH_LOSS_FILES[0]);

// The largest header or record of an own file: the buffer they are read into, kept off the stack. An observation line
// holds a whole observation
static constexpr size_t larger(const size_t a, const size_t b) {
    return a > b ? a : b;
}

static constexpr size_t LARGEST_LINE =
    larger(larger(larger(PersistenceRecord::bufferLength, ObservationRecord::bufferLength),
                  larger(InterceptRecord::bufferLength, FixRecord::bufferLength)),
           larger(larger(ResultRecord::bufferLength, ResultObservationRecord::bufferLength),
                  larger(ResultInterceptRecord::bufferLength, larger(PersistenceHeader::bufferLength,
                                                                     ArchiveHeader::bufferLength))));

static_assert(WaypointRecord::bufferLength <= LARGEST_LINE && WaypointsHeader::bufferLength <= LARGEST_LINE,
              "A waypoint line fits the line buffer");
static_assert(RouteRecord::bufferLength <= LARGEST_LINE && RoutesHeader::bufferLength <= LARGEST_LINE,
              "A route line fits the line buffer");
static_assert(TimeRecord::bufferLength <= LARGEST_LINE, "A time log line fits the line buffer");
static_assert(LunarPlanHeader::bufferLength <= LARGEST_LINE && LunarPlanRecord::bufferLength <= LARGEST_LINE,
              "A lunar plan line fits the line buffer");

static uint8_t lineBuffer[LARGEST_LINE];

// What the last check found of the files kept in one copy: the copy in use not sound, or no usable copy at all, to be
// deleted by the file repair
static bool ownDamaged[OWN_FILE_COUNT] = {};
static bool ownLost[OWN_FILE_COUNT] = {};

// What it found of the result log: a copy on the card not sound, by file and place; a place of the flash with no
// usable copy of a file, to be deleted with its other two; and no usable copy of a file on the card at all. The same of
// the time log, apart: its loss is its own
// The copies on the card not sound are marked in the records layer, kept across restarts (own_copy_marked)
static bool historyPlaceLost[RESULT_LOG_PLACES] = {};
static bool historyLost = false;
static bool timePlaceLost[RESULT_LOG_PLACES] = {};
static bool timeLost = false;

static bool history_marked(const size_t n, const uint8_t place) {
    return own_copy_marked(HISTORY_FILES[n].fileType, place);
}

static void mark_history(const size_t n, const uint8_t place, const bool marked) {
    mark_own_copy(HISTORY_FILES[n].fileType, place, marked);
}

static void clear_history_marks(const bool timeLog) {
    for (size_t n = timeLog ? TIME_LOG_FILE : 0; n < (timeLog ? HISTORY_FILE_COUNT : TIME_LOG_FILE); n++) {
        for (uint8_t place = 0; place < RESULT_LOG_PLACES; place++) {
            mark_history(n, place, false);
        }
    }
}

// What it found of the high-loss files: a copy not sound or missing, the card's and the flash's, marked as the
// history's are
static constexpr uint8_t CARD = OWN_COPY_CARD;
static constexpr uint8_t FLASH = OWN_COPY_FLASH;

static bool high_marked(const size_t n, const uint8_t medium) {
    return own_copy_marked(HIGH_LOSS_FILES[n].fileType, medium);
}

static void mark_high(const size_t n, const uint8_t medium, const bool marked) {
    mark_own_copy(HIGH_LOSS_FILES[n].fileType, medium, marked);
}

const own_file_info_t *own_file(const uint8_t fileType) {
    const own_file_info_t *found = nullptr;

    for (const own_file_info_t &info : OWN_FILES) {
        found = info.fileType == fileType ? &info : found;
    }

    return found;
}


// ************** One copy, raw

typedef struct own_copy_t {
    bool present;
    bool headerSound;       // Sound, and of the file's type
    write_mark_t mark;
    uint32_t lines;         // Whole lines after the header, by the length
} own_copy_t;

static bool read_raw(const int fd, const off_t position, uint8_t *bytes, const size_t size) {
    const bool found = lseek(fd, position, SEEK_SET) == position;

    return found && read(fd, bytes, size) == (ssize_t) size;
}

static bool write_raw(const int fd, const off_t position, const uint8_t *bytes, const size_t size) {
    const bool found = lseek(fd, position, SEEK_SET) == position;

    return found && write(fd, bytes, size) == (ssize_t) size;
}

static bool raw_sound(const uint8_t *bytes, const size_t size) {
    UbxChecksum checksum;
    checksum.reset();
    checksum.update(bytes, size - 2);

    return checksum.check(bytes[size - 2], bytes[size - 1]);
}

// The mark in the ten bytes before the header's checksum (MarkedHeader, records.h)
static write_mark_t raw_mark(const uint8_t *header, const size_t size) {
    uint16_t high = 0;
    uint32_t low = 0;
    write_mark_t mark;

    memcpy(&high, header + size - 12, sizeof(high));
    memcpy(&low, header + size - 10, sizeof(low));
    memcpy(&mark.boot, header + size - 6, sizeof(mark.boot));
    mark.device = ((uint64_t) high << 32) | low;

    return mark;
}

static own_copy_t examine(const char *path, const own_file_info_t &info) {
    uint8_t *header = lineBuffer;
    own_copy_t copy = {};

    const int fd = open_file(path, O_RDONLY);

    if (fd < 0) {
        return copy;
    }

    copy.present = true;
    const off_t length = lseek(fd, 0, SEEK_END);
    const bool headerRead = length >= (off_t) info.headerSize && read_raw(fd, 0, header, info.headerSize);
    close(fd);

    copy.headerSound = headerRead && raw_sound(header, info.headerSize) && header[0] == info.fileType;
    copy.mark = copy.headerSound ? raw_mark(header, info.headerSize) : write_mark_t();
    copy.lines = length > (off_t) info.headerSize ? (uint32_t) ((length - info.headerSize) / info.recordSize) : 0;

    return copy;
}


// ************** Reconciling

/*
 * Copies one copy over the other, the newer over the older: every line whose checksum checks, at its place, the header
 * last, so that a copy cut off on the way keeps its old mark and is copied again at the next startup
 */
static bool wrap_copy_own(const int from, const int to, const own_file_info_t &info, const uint32_t lines) {
    uint8_t *bytes = lineBuffer;
    uint32_t unsound = 0;

    for (uint32_t line = 0; line < lines; line++) {
        const off_t position = (off_t) (info.headerSize + line * info.recordSize);
        const bool sound = read_raw(from, position, bytes, info.recordSize) && raw_sound(bytes, info.recordSize);
        const bool written = sound && write_raw(to, position, bytes, info.recordSize);

        unsound += written ? 0 : 1;
    }

    const bool headerRead = read_raw(from, 0, bytes, info.headerSize) && raw_sound(bytes, info.headerSize);
    const bool headerWritten = headerRead && fsync(to) == 0 && write_raw(to, 0, bytes, info.headerSize) &&
                               fsync(to) == 0;

    if (unsound > 0) {
        LOG_ERROR("ER1301", "%s: %lu lines not sound or not written in the copy", info.label, (unsigned long) unsound);
    }

    return headerWritten && unsound == 0;
}

static bool copy_own(const char *fromPath, const char *toPath, const own_file_info_t &info, const uint32_t lines) {
    const int from = open_file(fromPath, O_RDONLY);

    if (from < 0) {
        LOG_ERROR("ER1302", "%s: %s could not be opened to copy from", info.label, fromPath);
        return false;
    }

    if (file_exists(toPath)) {
        unlink(toPath);
    }

    const int to = open_file(toPath, O_RDWR | O_CREAT | O_EXCL, 0666);

    if (to < 0) {
        close(from);
        LOG_ERROR("ER1303", "%s: %s could not be made to copy into", info.label, toPath);
        return false;
    }

    const bool copied = wrap_copy_own(from, to, info, lines);
    close(to);
    close(from);

    return copied;
}

own_reconcile_t reconcile_own_file(const own_file_info_t &info, const char *cardPath) {
    char flashPath[DATA_PATH_LENGTH];

    const bool flashPresent = card_mounted() && flash_path_of(cardPath, flashPath, sizeof(flashPath)) &&
                              file_exists(flashPath);

    if (!flashPresent) {
        return OWN_NOTHING;
    }

    const own_copy_t card = examine(cardPath, info);
    const own_copy_t flash = examine(flashPath, info);

    /*
     * A low-loss file whose flash copy, left by a voyage without the card, is newer than the card's, or the card's is
     * not usable, or of another device: the navigator chooses. Otherwise the flash's is left over, and a disposable
     * file is made again, by the device or the navigator
     */
    const bool otherDevice = card.headerSound && card.mark.device != flash.mark.device;
    const bool flashNewer = !card.headerSound || otherDevice || flash.mark.boot > card.mark.boot;
    const bool toChoose = file_storage(info.fileType) == STORAGE_LOW_LOSS && flash.headerSound && flashNewer;

    if (toChoose) {
        LOG_STATUS("%s: the flash's copy, boot %lu, is newer than the card's or of another device; kept apart until "
                   "the navigator chooses", info.label, (unsigned long) flash.mark.boot);
        keep_flash_copy_apart(cardPath);
        return OWN_TO_CHOOSE;
    }

    const bool deleted = unlink(flashPath) == 0;

    if (!deleted) {
        LOG_ERROR("ER1310", "%s: the flash's copy, left from a time without the card, could not be deleted, %s",
                  info.label, flashPath);
        return OWN_FAILED;
    }

    LOG_STATUS("%s: the flash's copy, left from a time without the card, deleted", info.label);
    return OWN_FLASH_DELETED;
}

// ************** The high-loss files

const own_file_info_t *high_loss_file(const uint8_t fileType) {
    const own_file_info_t *found = nullptr;

    for (const own_file_info_t &info : HIGH_LOSS_FILES) {
        found = info.fileType == fileType ? &info : found;
    }

    return found;
}

static bool merge_waypoint_copies(const char *cardPath, const char *flashPath, uint32_t *added, uint32_t *updated) {
    const working_path_t cardOnly = { cardPath, cardPath };
    const working_path_t flashOnly = { flashPath, flashPath };
    WaypointFile card = WaypointFile(cardOnly, false);
    WaypointFile flash = WaypointFile(flashOnly, false);

    const bool opened = card.begin() && flash.begin();
    const bool merged = opened && merge_waypoints(card, flash, added, updated);
    card.end();
    flash.end();

    return merged;
}

/*
 * The card's routes into the flash's, each point's number translated from the card's waypoint file to the flash's: the
 * card's waypoints still as that device wrote them, the flash's merged with them already
 */
static bool merge_route_copies(const char *cardPath, const char *flashPath, uint32_t *added, uint32_t *updated,
                               uint32_t *pointsLost) {
    char flashWaypointsPath[DATA_PATH_LENGTH];
    const char *cardWaypointsPath = working_path(MAIN_WAYPOINTS);

    if (!flash_path_of(cardWaypointsPath, flashWaypointsPath, sizeof(flashWaypointsPath))) {
        return false;
    }

    const working_path_t cardOnly = { cardPath, cardPath };
    const working_path_t flashOnly = { flashPath, flashPath };
    const working_path_t cardWaypointsOnly = { cardWaypointsPath, cardWaypointsPath };
    const working_path_t flashWaypointsOnly = { flashWaypointsPath, flashWaypointsPath };
    RouteFile card = RouteFile(cardOnly, false);
    RouteFile flash = RouteFile(flashOnly, false);
    WaypointFile cardWaypoints = WaypointFile(cardWaypointsOnly, false);
    WaypointFile flashWaypoints = WaypointFile(flashWaypointsOnly, false);

    const bool opened = card.begin() && flash.begin() && cardWaypoints.begin() && flashWaypoints.begin();
    // A route is never updated by a merge: the same as one here, or added beside it (merge_routes)
    uint32_t same = 0;
    *updated = 0;
    const bool merged = opened && merge_routes(card, flash, cardWaypoints, flashWaypoints, added, &same, pointsLost);

    // Route-only waypoints no route names, as a merge of before left them: deleted in the flash's
    uint32_t *unused = nullptr;
    uint32_t unusedCount = 0;
    const bool looked = merged && unused_route_only(flash, flashWaypoints, &unused, &unusedCount);
    uint32_t removed = 0;

    for (uint32_t n = 0; looked && n < unusedCount; n++) {
        removed += flashWaypoints.remove(unused[n]) ? 1 : 0;
    }

    free(unused);
    card.end();
    flash.end();
    cardWaypoints.end();
    flashWaypoints.end();

    if (removed > 0) {
        LOG_STATUS("Routes: %lu route-only waypoints no route names any more, deleted", (unsigned long) removed);
    }

    // The flash's waypoints changed: onto the card, and their index built again
    const own_file_info_t *waypointsInfo = high_loss_file(FILE_TYPE_WAYPOINTS);
    const bool copied = removed == 0 || (waypointsInfo != nullptr &&
                                         copy_own(flashWaypointsPath, cardWaypointsPath, *waypointsInfo,
                                                  examine(flashWaypointsPath, *waypointsInfo).lines));

    if (removed > 0) {
        unlink_own_file(working_path(WAYPOINT_INDEX));
    }

    if (!copied) {
        LOG_ERROR("ER1324", "Waypoints: route-only ones deleted in the flash, but not copied to the card");
    }

    return merged && looked && copied;
}

// The card's compass log, of another device, into the flash's: every observation by its creator (merge_compass_logs)
static bool merge_compass_copies(const char *cardPath, const char *flashPath, uint32_t *added, uint32_t *updated) {
    const working_path_t cardOnly = { cardPath, cardPath };
    const working_path_t flashOnly = { flashPath, flashPath };
    CompassLog card = CompassLog(cardOnly, false);
    CompassLog flash = CompassLog(flashOnly, false);

    const bool opened = card.begin() && flash.begin();
    const bool merged = opened && merge_compass_logs(card, flash, added, updated);
    card.end();
    flash.end();

    return merged;
}

static own_merge_summary_t mergeSummary;

const own_merge_summary_t &own_merge_summary() {
    return mergeSummary;
}

// What a merge of a file did, into the summary
static void summarise_merge(const uint8_t fileType, const bool done, const uint32_t added, const uint32_t updated,
                            const uint32_t pointsLost) {
    if (fileType == FILE_TYPE_COMPASS_LOG) {
        mergeSummary.compassMerged = true;
        mergeSummary.compassFailed = !done;
        mergeSummary.compassAdded = added;
        mergeSummary.compassUpdated = updated;
        return;
    }

    const bool waypoints = fileType == FILE_TYPE_WAYPOINTS;
    (waypoints ? mergeSummary.waypointsMerged : mergeSummary.routesMerged) = true;
    (waypoints ? mergeSummary.waypointsFailed : mergeSummary.routesFailed) = !done;
    (waypoints ? mergeSummary.waypointsAdded : mergeSummary.routesAdded) = added;
    (waypoints ? mergeSummary.waypointsUpdated : mergeSummary.routesUpdated) = updated;
    mergeSummary.pointsLost += pointsLost;
}

/*
 * The card's copy, of another device, merged into the flash's, and the result copied back over the card's. The
 * routes name waypoints by the numbers of the card's waypoint file: they are merged after the waypoints, before the
 * card's waypoints are copied over
 */
static own_reconcile_t merge_copies(const own_file_info_t &info, const char *cardPath, const char *flashPath) {
    uint32_t added = 0;
    uint32_t updated = 0;
    uint32_t pointsLost = 0;

    const bool merged = info.fileType == FILE_TYPE_WAYPOINTS ? merge_waypoint_copies(cardPath, flashPath, &added,
                                                                                     &updated)
                      : info.fileType == FILE_TYPE_ROUTES ? merge_route_copies(cardPath, flashPath, &added, &updated,
                                                                               &pointsLost)
                      : info.fileType == FILE_TYPE_COMPASS_LOG ? merge_compass_copies(cardPath, flashPath, &added,
                                                                                      &updated)
                      : false;

    if (!merged) {
        LOG_ERROR("ER1316", "%s: the card's, of another device, could not be merged; the flash's kept apart", info.label);
        summarise_merge(info.fileType, false, added, updated, pointsLost);
        keep_flash_copy_apart(cardPath);
        return OWN_FAILED;
    }

    const own_file_info_t *routes = high_loss_file(FILE_TYPE_ROUTES);

    if (info.fileType == FILE_TYPE_WAYPOINTS && routes != nullptr) {
        reconcile_high_loss_file(*routes, working_path(routes->paths));
    }

    const own_copy_t result = examine(flashPath, info);
    const bool copied = copy_own(flashPath, cardPath, info, result.lines);

    if (!copied) {
        LOG_ERROR("ER1317", "%s: merged in the flash, but not copied back to the card", info.label);
        summarise_merge(info.fileType, false, added, updated, pointsLost);
        return OWN_FAILED;
    }

    LOG_STATUS("%s: the card's, of another device, merged: %lu added, %lu updated", info.label,
               (unsigned long) added, (unsigned long) updated);

    summarise_merge(info.fileType, true, added, updated, pointsLost);

    if (pointsLost > 0) {
        LOG_ERROR("ER1320", "%s: %lu points left out, their waypoints not among those merged", info.label,
                  (unsigned long) pointsLost);
    }

    return OWN_MERGED;
}

own_reconcile_t reconcile_high_loss_file(const own_file_info_t &info, const char *cardPath) {
    char flashPath[DATA_PATH_LENGTH];

    if (!card_mounted() || !flash_path_of(cardPath, flashPath, sizeof(flashPath))) {
        return OWN_NOTHING;
    }

    const own_copy_t card = examine(cardPath, info);
    const own_copy_t flash = examine(flashPath, info);

    if (!card.headerSound && !flash.headerSound) {
        return OWN_NOTHING;
    }

    const bool otherDevice = card.headerSound && flash.headerSound && card.mark.device != flash.mark.device;

    if (otherDevice) {
        return merge_copies(info, cardPath, flashPath);
    }

    const bool flashNewer = flash.headerSound && (!card.headerSound || flash.mark.boot > card.mark.boot);
    const bool cardNewer = card.headerSound && (!flash.headerSound || card.mark.boot > flash.mark.boot);

    if (flashNewer) {
        LOG_STATUS("%s: the flash's copy is the newer, boot %lu; the card's made from it", info.label,
                   (unsigned long) flash.mark.boot);
        return copy_own(flashPath, cardPath, info, flash.lines) ? OWN_CARD_REFRESHED : OWN_FAILED;
    }

    if (cardNewer) {
        LOG_STATUS("%s: the card's copy is the newer, boot %lu; the flash's made from it", info.label,
                   (unsigned long) card.mark.boot);
        return copy_own(cardPath, flashPath, info, card.lines) ? OWN_FLASH_REFRESHED : OWN_FAILED;
    }

    return OWN_SAME;
}

/*
 * The results of a log in the flash added to the end of every copy on the card, each copy on its own; a first result
 * that is already the card's last is not added again. True if every copy took them
 */
static bool add_to_card_history(ResultLog &from) {
    const bool present = from.exists();

    if (!present) {
        return true;
    }

    const bool opened = from.begin();
    const uint32_t count = opened ? from.results.getCount() : 0;
    bool added = opened;

    for (uint8_t place = 0; place < RESULT_LOG_CARD_COPIES && opened; place++) {
        ResultLog &to = resultLogs[place];
        const bool begun = to.begin();
        uint32_t copied = 0;

        for (uint32_t index = 0; index < count && begun; index++) {
            const bool already = index == 0 && to.lastIs(from, 0);
            const bool done = already || to.copyResult(from, index);

            copied += done && !already ? 1 : 0;
            added = added && done;
        }

        if (begun) {
            to.end();
        }

        if (copied > 0) {
            LOG_STATUS("Result log: %lu results from the flash added to copy %u on the card", (unsigned long) copied,
                       (unsigned) place + 1);
        }

        added = added && begun;
    }

    if (opened) {
        from.end();
    }

    if (!added) {
        LOG_ERROR("ER1311", "Result log: the results in the flash, %s, not added to every copy on the card",
                  from.results.path());
    }

    return added;
}

// The flash copies of the result log from before its places (records.h), the navigator's and the self test's: no
// longer read, so their room is given back
static const char *RETIRED_FLASH_FILES[] = {
    "/flash/navi/results.bin", "/flash/navi/result-observations.bin", "/flash/navi/result-intercepts.bin",
    "/flash/navi/test/results.bin", "/flash/navi/test/result-observations.bin",
    "/flash/navi/test/result-intercepts.bin",
};

static void delete_retired_flash_files() {
    for (const char *path : RETIRED_FLASH_FILES) {
        const bool present = file_exists(path);

        if (present && unlink(path) == 0) {
            LOG_STATUS("Own files: %s, of an earlier placement, deleted", path);
        }
    }
}

bool own_merge_pending() {
    char flashPath[DATA_PATH_LENGTH];

    for (const own_file_info_t &info : HIGH_LOSS_FILES) {
        const char *cardPath = working_path(info.paths);
        const bool named = flash_path_of(cardPath, flashPath, sizeof(flashPath));
        const own_copy_t card = named ? examine(cardPath, info) : own_copy_t();
        const own_copy_t flash = named ? examine(flashPath, info) : own_copy_t();

        if (card.headerSound && flash.headerSound && card.mark.device != flash.mark.device) {
            LOG_STATUS("%s: the card's of another device; the navigator asked before it is merged", info.label);
            return true;
        }
    }

    return false;
}

void reconcile_own_files() {
    mergeSummary = own_merge_summary_t();
    delete_retired_flash_files();

    if (!card_mounted()) {
        LOG_STATUS("Own files: flash-only mode, nothing to reconcile");
        return;
    }

    for (const own_file_info_t &info : OWN_FILES) {
        reconcile_own_file(info, working_path(info.paths));
    }

    for (const own_file_info_t &info : HIGH_LOSS_FILES) {
        const own_reconcile_t outcome = reconcile_high_loss_file(info, working_path(info.paths));
        const bool changed = outcome == OWN_MERGED || outcome == OWN_CARD_REFRESHED || outcome == OWN_FLASH_REFRESHED;

        // The waypoints changed under their index: deleted, to be built again from them (WaypointLibrary)
        if (changed && info.fileType == FILE_TYPE_WAYPOINTS) {
            unlink_own_file(working_path(WAYPOINT_INDEX));
            LOG_STATUS("Waypoint index deleted, to be built again from the waypoints");
        }
    }

    // The results written without the card, then the last result, in case the card missed it; the flash's history
    // deleted once the card's copies have it
    const bool historyAdded = add_to_card_history(resultLogs[RESULT_LOG_FLASH]);

    if (historyAdded) {
        resultLogs[RESULT_LOG_FLASH].remove();
    }

    add_to_card_history(resultLogs[RESULT_LOG_LAST]);

    // The time sights taken without the card, likewise
    add_flash_times_to_card();
}


// ************** The navigator's choice

// The n-th file kept in one copy whose flash copy is kept apart and still there; OWN_FILE_COUNT if none
static size_t choice_file(const uint8_t n) {
    char flashPath[DATA_PATH_LENGTH];
    uint8_t found = 0;

    for (size_t index = 0; index < OWN_FILE_COUNT; index++) {
        const char *cardPath = working_path(OWN_FILES[index].paths);
        const bool waiting = flash_copy_kept_apart(cardPath) && flash_path_of(cardPath, flashPath, sizeof(flashPath))
                             && file_exists(flashPath);

        if (waiting && found == n) {
            return index;
        }

        found += waiting ? 1 : 0;
    }

    return OWN_FILE_COUNT;
}

uint8_t own_choices_pending() {
    uint8_t pending = 0;

    while (choice_file(pending) < OWN_FILE_COUNT) {
        pending++;
    }

    return pending;
}

bool own_choice_describe(const uint8_t n, own_choice_info_t *choice) {
    char flashPath[DATA_PATH_LENGTH];
    const size_t index = choice_file(n);

    if (index == OWN_FILE_COUNT) {
        return false;
    }

    const own_file_info_t &info = OWN_FILES[index];
    const char *cardPath = working_path(info.paths);
    const own_copy_t card = examine(cardPath, info);
    const own_copy_t flash = flash_path_of(cardPath, flashPath, sizeof(flashPath)) ? examine(flashPath, info)
                                                                                    : own_copy_t();

    choice->label = info.label;
    choice->cardUsable = card.headerSound;
    choice->card = card.mark;
    choice->flash = flash.mark;
    return true;
}

bool resolve_own_choice(const uint8_t n, const own_choice_t choice) {
    char flashPath[DATA_PATH_LENGTH];
    const size_t index = choice_file(n);

    if (index == OWN_FILE_COUNT) {
        return false;
    }

    const own_file_info_t &info = OWN_FILES[index];
    const char *cardPath = working_path(info.paths);
    const bool named = flash_path_of(cardPath, flashPath, sizeof(flashPath));
    const own_copy_t flash = named ? examine(flashPath, info) : own_copy_t();

    // The flash's taken: copied over the card's, line by line, the header last
    const bool taken = choice != OWN_TAKE_FLASH || copy_own(flashPath, cardPath, info, flash.lines);
    const bool cardCleared = choice != OWN_CLEAR || !file_exists(cardPath) || unlink(cardPath) == 0;
    const bool flashDeleted = named && taken && unlink(flashPath) == 0;

    if (!taken || !cardCleared || !flashDeleted) {
        LOG_ERROR("ER1312", "%s: the navigator's choice could not be carried out, %s", info.label, cardPath);
        return false;
    }

    LOG_STATUS("%s: %s", info.label, choice == OWN_TAKE_FLASH ? "the flash's copy taken onto the card"
                                    : choice == OWN_CLEAR ? "cleared, on the card and in the flash"
                                    : "the card's copy kept, the flash's deleted");
    return true;
}


// ************** Checking and repairing

// Every line of a copy sound, and its header: false if any is not, or the copy is missing
static bool copy_sound(const char *path, const own_file_info_t &info) {
    uint8_t *bytes = lineBuffer;
    const own_copy_t copy = examine(path, info);
    const int fd = copy.headerSound ? open_file(path, O_RDONLY) : -1;

    if (fd < 0) {
        return false;
    }

    uint32_t unsound = 0;

    for (uint32_t line = 0; line < copy.lines; line++) {
        const off_t position = (off_t) (info.headerSize + line * info.recordSize);
        const bool sound = read_raw(fd, position, bytes, info.recordSize) && raw_sound(bytes, info.recordSize);
        unsound += sound ? 0 : 1;
    }

    close(fd);
    return unsound == 0;
}

// Whether a copy's header is usable, read twice: a read that fails once, the commonest fault of a card, is no reason
static bool header_usable(const char *path, const own_file_info_t &info) {
    return examine(path, info).headerSound || examine(path, info).headerSound;
}

// The files kept in one copy: the copy in use, the card's, or the flash's without the card
static int check_single_copies() {
    char flashPath[DATA_PATH_LENGTH];
    int bad = 0;

    for (size_t n = 0; n < OWN_FILE_COUNT; n++) {
        const own_file_info_t &info = OWN_FILES[n];
        const char *cardPath = working_path(info.paths);
        const bool flashNamed = flash_path_of(cardPath, flashPath, sizeof(flashPath));
        const char *path = card_mounted() ? cardPath : flashPath;

        ownLost[n] = false;
        ownDamaged[n] = false;

        // A file the device has not written yet has nothing to check
        if ((!card_mounted() && !flashNamed) || !file_exists(path)) {
            continue;
        }

        /*
         * With no usable header, as a file from before a change of layout, there is nothing to keep: the file repair
         * deletes it, and it starts over when next written. So too a disposable file not sound, cheap to make again. Not persistence, open for the device's life: its startup starts such a file over
         */
        const bool usable = examine(path, info).headerSound;
        const bool sound = usable && copy_sound(path, info);
        const bool disposable = file_storage(info.fileType) == STORAGE_DISPOSABLE;
        ownLost[n] = (!usable || (!sound && disposable)) && info.fileType != FILE_TYPE_PERSISTENCE;

        // A low-loss file with lines not sound has no other copy to repair them from: the navigator clears it when
        // it is in the way
        ownDamaged[n] = !sound && !ownLost[n];

        if (ownLost[n]) {
            LOG_ERROR("ER1308", "%s: not usable, to be deleted by the file repair, %s", info.label, path);
        }

        if (ownDamaged[n]) {
            LOG_ERROR("ER1305", "%s: not sound, and no other copy to repair it from, %s", info.label, path);
        }

        bad += ownLost[n] || ownDamaged[n] ? 1 : 0;
    }

    return bad;
}

// The path of a file of the result log at a place, if the place is in use and the file there
static bool history_present(const own_file_info_t &info, const uint8_t place, char *path, const size_t size) {
    return result_log_reachable(place) && result_log_path(place, info.paths.navigator, path, size) &&
           file_exists(path);
}

/*
 * The result log at every place in use. On the card, a copy missing where another is there, or not sound, is damaged,
 * to be repaired from the others; no usable copy of a file anywhere on the card, and the history starts over. In the
 * flash, a file with no usable header is deleted with its other two; lines not sound there have no copy to be repaired
 * from
 */
static int check_history() {
    char path[DATA_PATH_LENGTH];
    int bad = 0;

    historyLost = false;
    timeLost = false;
    memset(historyPlaceLost, 0, sizeof(historyPlaceLost));
    memset(timePlaceLost, 0, sizeof(timePlaceLost));

    for (size_t n = 0; n < HISTORY_FILE_COUNT; n++) {
        const own_file_info_t &info = HISTORY_FILES[n];
        const bool timeLog = n == TIME_LOG_FILE;
        bool *placeLost = timeLog ? timePlaceLost : historyPlaceLost;
        uint8_t cardPresent = 0;
        uint8_t cardUsable = 0;

        for (uint8_t place = 0; place < RESULT_LOG_CARD_COPIES; place++) {
            const bool present = history_present(info, place, path, sizeof(path));
            cardPresent += present ? 1 : 0;
            cardUsable += present && header_usable(path, info) ? 1 : 0;
        }

        const bool lost = cardPresent > 0 && cardUsable == 0;
        historyLost = historyLost || (!timeLog && lost);
        timeLost = timeLost || (timeLog && lost);

        for (uint8_t place = 0; place < RESULT_LOG_PLACES; place++) {
            // A place out of reach, the card's without the card, keeps its mark until it is looked at again
            if (!result_log_reachable(place) || !kept_at(n, place)) {
                continue;
            }

            const bool onCard = place < RESULT_LOG_CARD_COPIES;
            const bool present = history_present(info, place, path, sizeof(path));
            const bool missing = onCard && !present && cardPresent > 0 && result_log_reachable(place);
            const bool usable = present && examine(path, info).headerSound;
            const bool sound = usable && copy_sound(path, info);

            placeLost[place] = placeLost[place] || (!onCard && present && !usable);
            mark_history(n, place, missing || (present && !sound && (onCard || usable)));

            if (history_marked(n, place)) {
                LOG_ERROR("ER1313", "%s at place %u of the result log: %s", info.label, (unsigned) place + 1,
                          missing ? "missing" : "not sound");
            }

            bad += history_marked(n, place) || (!onCard && present && !usable) ? 1 : 0;
        }
    }

    if (historyLost) {
        LOG_ERROR("ER1314", "Result log: a file with no usable copy on the card; the history to start over by the "
                  "file repair");
    }

    if (timeLost) {
        LOG_ERROR("ER1326", "Time log: no usable copy on the card; to start over by the file repair");
    }

    return bad;
}

/*
 * The high-loss files: each copy in use read through. A copy not sound, or missing where the other is there, is
 * damaged, to be repaired from the other. One with no usable copy at all is reported, never deleted: it costs much to
 * lose, and the device works on without it
 */
static int check_high_loss() {
    char flashPath[DATA_PATH_LENGTH];
    int bad = 0;

    for (size_t n = 0; n < HIGH_LOSS_COUNT; n++) {
        const own_file_info_t &info = HIGH_LOSS_FILES[n];
        const char *cardPath = working_path(info.paths);
        const bool flashNamed = flash_path_of(cardPath, flashPath, sizeof(flashPath));
        const bool flashUsed = flashNamed && !(card_mounted() && flash_copy_kept_apart(cardPath));

        const bool onCard = card_mounted() && file_exists(cardPath);
        const bool inFlash = flashUsed && file_exists(flashPath);

        // A copy not looked at, the card's without the card, keeps its mark
        mark_high(n, CARD, card_mounted() ? (onCard || inFlash) && !copy_sound(cardPath, info) : high_marked(n, CARD));
        mark_high(n, FLASH, flashUsed ? (onCard || inFlash) && !copy_sound(flashPath, info) : high_marked(n, FLASH));

        if (high_marked(n, CARD)) {
            LOG_ERROR("ER1318", "%s: the card's copy not sound, or missing, %s", info.label, cardPath);
        }

        if (high_marked(n, FLASH)) {
            LOG_ERROR("ER1319", "%s: the flash's copy not sound, or missing, %s", info.label, flashPath);
        }

        bad += (high_marked(n, CARD) ? 1 : 0) + (high_marked(n, FLASH) ? 1 : 0);
    }

    return bad;
}

// What the last check's walk of the route lists found to tidy: points no list holds, or the free slots miscounted
static bool routesToTidy = false;
// Route-only waypoints no route names, found by the last check
static bool routeOnlyUnused = false;

/*
 * The route-only waypoints of the main files no route names; false if they could not be looked through. Without a
 * route file every one is unused: a route that comes back in a merge brings its waypoints with it (the user,
 * 2026-12-16). A route file that is there but cannot be opened names no waypoint, so nothing is found
 */
static bool find_unused_route_only(uint32_t **slots, uint32_t *count) {
    RouteFile routes = RouteFile(MAIN_ROUTES);
    *slots = nullptr;
    *count = 0;

    const bool routesPresent = own_file_exists(routes.path());
    const bool opened = (!routesPresent || routes.begin()) && mainWaypoints.begin();
    const bool looked = opened && unused_route_only(routes, mainWaypoints, slots, count);
    routes.end();
    mainWaypoints.end();

    return looked;
}

/*
 * The route lists walked, in the copy in use (RouteFile::walk): a route whose list does not hold together is reported,
 * left for the navigator to delete; points no route holds, as a change cut short leaves them, are for the file repair
 * to free. Counts 1 if the file has either
 */
static int check_route_lists() {
    RouteFile routes = RouteFile(MAIN_ROUTES);
    route_walk_t walk;
    routesToTidy = false;

    if (!own_file_exists(routes.path())) {
        return 0;
    }

    const bool walked = routes.begin() && routes.walk(&walk, false);
    routes.end();

    if (!walked) {
        LOG_ERROR("ER1321", "Routes: the lists could not be walked, %s", routes.path());
        return 1;
    }

    routesToTidy = walk.freeable > 0 || walk.freeMiscounted;

    if (walk.broken > 0) {
        LOG_ERROR("ER1322", "Routes: %lu routes whose list does not hold together; to be deleted by the navigator",
                  (unsigned long) walk.broken);
    }

    if (routesToTidy) {
        LOG_ERROR("ER1323", "Routes: %lu points no route holds%s; to be freed by the file repair",
                  (unsigned long) walk.freeable, walk.freeMiscounted ? ", the free slots miscounted" : "");
    }

    return walk.broken > 0 || routesToTidy ? 1 : 0;
}

// The route-only waypoints no route names, with a route file or without: counts 1 if there are any
static int check_unused_route_only() {
    routeOnlyUnused = false;

    if (!own_file_exists(working_path(MAIN_WAYPOINTS))) {
        return 0;
    }

    uint32_t *unused = nullptr;
    uint32_t unusedCount = 0;
    const bool looked = find_unused_route_only(&unused, &unusedCount);
    free(unused);
    routeOnlyUnused = looked && unusedCount > 0;

    if (routeOnlyUnused) {
        LOG_ERROR("ER1325", "Routes: %lu route-only waypoints no route names; to be deleted by the file repair",
                  (unsigned long) unusedCount);
    }

    return routeOnlyUnused || !looked ? 1 : 0;
}

int check_own_copies() {
    return check_single_copies() + check_history() + check_high_loss() + check_route_lists() +
           check_unused_route_only();
}

bool own_copies_marked() {
    bool marked = historyLost || timeLost;

    for (size_t n = 0; n < HIGH_LOSS_COUNT; n++) {
        marked = marked || high_marked(n, CARD) || high_marked(n, FLASH);
    }

    for (size_t n = 0; n < OWN_FILE_COUNT; n++) {
        marked = marked || ownDamaged[n] || ownLost[n];
    }

    for (size_t n = 0; n < HISTORY_FILE_COUNT; n++) {
        for (uint8_t place = 0; place < RESULT_LOG_PLACES; place++) {
            marked = marked || history_marked(n, place) || historyPlaceLost[place] || timePlaceLost[place];
        }
    }

    return marked;
}

/*
 * The damaged copy repaired from the other: its header, if not sound, and every line not sound in it or missing, from
 * the other where it is sound there. True if afterwards the copy is sound
 */
static bool wrap_repair_own(const int damaged, const int good, const own_file_info_t &info, const uint32_t lines) {
    uint8_t *bytes = lineBuffer;
    uint32_t failed = 0;

    for (uint32_t line = 0; line < lines; line++) {
        const off_t position = (off_t) (info.headerSize + line * info.recordSize);
        const bool soundHere = read_raw(damaged, position, bytes, info.recordSize) &&
                               raw_sound(bytes, info.recordSize);

        if (soundHere) {
            continue;
        }

        const bool soundThere = read_raw(good, position, bytes, info.recordSize) && raw_sound(bytes, info.recordSize);
        const bool written = soundThere && write_raw(damaged, position, bytes, info.recordSize);
        failed += written ? 0 : 1;
    }

    const bool headerHere = read_raw(damaged, 0, bytes, info.headerSize) && raw_sound(bytes, info.headerSize);
    const bool headerThere = !headerHere && read_raw(good, 0, bytes, info.headerSize) &&
                             raw_sound(bytes, info.headerSize);
    const bool headerWritten = headerHere || (headerThere && write_raw(damaged, 0, bytes, info.headerSize));
    const bool synced = fsync(damaged) == 0;

    return failed == 0 && headerWritten && synced;
}

static bool repair_own_copy(const char *damagedPath, const char *goodPath, const own_file_info_t &info) {
    const own_copy_t good = examine(goodPath, info);
    const own_copy_t damagedCopy = examine(damagedPath, info);

    if (!good.headerSound) {
        LOG_ERROR("ER1307", "%s: no sound copy to repair %s from", info.label, damagedPath);
        return false;
    }

    // A copy missing, or of another device, is not mended line by line: made afresh from the other
    if (!damagedCopy.present) {
        return copy_own(goodPath, damagedPath, info, good.lines);
    }

    const int damaged = open_file(damagedPath, O_RDWR);
    const int other = open_file(goodPath, O_RDONLY);
    const uint32_t lines = good.lines > damagedCopy.lines ? good.lines : damagedCopy.lines;
    const bool repaired = damaged >= 0 && other >= 0 && wrap_repair_own(damaged, other, info, lines);

    if (damaged >= 0) {
        close(damaged);
    }

    if (other >= 0) {
        close(other);
    }

    return repaired && copy_sound(damagedPath, info);
}

/*
 * The files kept in one copy marked lost, if they are still not usable when looked at again, deleted, each to start
 * over when next written; a disposable file not sound deleted as it is, to be made again. Counted into startedOver and
 * failed
 */
static void delete_lost_files(int *startedOver, int *failed) {
    char flashPath[DATA_PATH_LENGTH];

    for (size_t n = 0; n < OWN_FILE_COUNT; n++) {
        const own_file_info_t &info = OWN_FILES[n];
        const char *cardPath = working_path(info.paths);
        const char *path = card_mounted() ? cardPath : (flash_path_of(cardPath, flashPath, sizeof(flashPath))
                                                        ? flashPath : cardPath);
        const bool disposable = file_storage(info.fileType) == STORAGE_DISPOSABLE;

        // The check may have met a passing read error, or the file may have been started over and written since
        const bool confirmed = ownLost[n] && (disposable || !header_usable(path, info));

        if (ownLost[n] && !confirmed) {
            LOG_STATUS("%s: usable when looked at again, not deleted", info.label);
        }

        ownLost[n] = false;

        if (!confirmed) {
            continue;
        }

        const bool deleted = unlink(path) == 0 || !file_exists(path);

        if (!deleted) {
            LOG_ERROR("ER1309", "%s: could not be deleted, %s", info.label, path);
        }

        ownDamaged[n] = false;
        *startedOver += deleted ? 1 : 0;
        *failed += deleted ? 0 : 1;
    }
}

// The card's copy of a file of the result log the others are repaired from: sound, and with the most lines
static bool history_source(const own_file_info_t &info, char *path, const size_t size) {
    char candidate[DATA_PATH_LENGTH];
    uint32_t mostLines = 0;
    bool found = false;

    for (uint8_t place = 0; place < RESULT_LOG_CARD_COPIES; place++) {
        const bool present = history_present(info, place, candidate, sizeof(candidate));
        const own_copy_t copy = present ? examine(candidate, info) : own_copy_t();
        const bool better = present && copy.headerSound && (!found || copy.lines > mostLines) &&
                            copy_sound(candidate, info);

        if (better) {
            strncpy(path, candidate, size - 1);
            path[size - 1] = 0;
            mostLines = copy.lines;
            found = true;
        }
    }

    return found;
}

// The result log: the card's damaged copies from the soundest, the flash's places with no usable file deleted, and a
// history with no usable copy on the card started over
static void repair_history(int *repaired, int *failed, int *startedOver) {
    char path[DATA_PATH_LENGTH];
    char source[DATA_PATH_LENGTH];

    for (uint8_t place = RESULT_LOG_CARD_COPIES; place < RESULT_LOG_PLACES; place++) {
        if (!historyPlaceLost[place]) {
            continue;
        }

        const bool removed = resultLogs[place].remove();
        *startedOver += removed ? 1 : 0;
        *failed += removed ? 0 : 1;
        historyPlaceLost[place] = false;
    }

    for (uint8_t place = RESULT_LOG_CARD_COPIES; place < RESULT_LOG_PLACES; place++) {
        if (!timePlaceLost[place]) {
            continue;
        }

        const bool removed = remove_time_log(place);
        *startedOver += removed ? 1 : 0;
        *failed += removed ? 0 : 1;
        timePlaceLost[place] = false;
    }

    if (timeLost) {
        bool removed = true;

        for (uint8_t place = 0; place < RESULT_LOG_CARD_COPIES; place++) {
            removed = remove_time_log(place) && removed;
        }

        LOG_ERROR("ER1327", "Time log: no usable copy on the card, started over");
        *startedOver += removed ? 1 : 0;
        *failed += removed ? 0 : 1;
        timeLost = false;
        clear_history_marks(true);
    }

    if (historyLost) {
        bool removed = true;

        for (uint8_t place = 0; place < RESULT_LOG_CARD_COPIES; place++) {
            removed = removed && resultLogs[place].remove();
        }

        LOG_ERROR("ER1315", "Result log: no usable copy on the card, the history started over");
        *startedOver += removed ? 1 : 0;
        *failed += removed ? 0 : 1;
        historyLost = false;
        clear_history_marks(false);
    }

    for (size_t n = 0; n < HISTORY_FILE_COUNT; n++) {
        const own_file_info_t &info = HISTORY_FILES[n];
        const bool sourceFound = history_source(info, source, sizeof(source));

        for (uint8_t place = 0; place < RESULT_LOG_PLACES; place++) {
            const bool toRepair = history_marked(n, place) && place < RESULT_LOG_CARD_COPIES &&
                                  result_log_reachable(place);

            if (!toRepair) {
                continue;
            }

            const bool done = sourceFound && result_log_path(place, info.paths.navigator, path, sizeof(path)) &&
                              strcmp(path, source) != 0 && repair_own_copy(path, source, info);
            mark_history(n, place, !done);
            *repaired += done ? 1 : 0;
            *failed += done ? 0 : 1;
        }

        // The flash's lines not sound have no other copy to be repaired from
        for (uint8_t place = RESULT_LOG_CARD_COPIES; place < RESULT_LOG_PLACES; place++) {
            *failed += history_marked(n, place) ? 1 : 0;
        }
    }
}

// A damaged copy of a high-loss file from the other, where the other is sound; else not repaired
static void repair_high_loss(int *repaired, int *failed) {
    char flashPath[DATA_PATH_LENGTH];

    for (size_t n = 0; n < HIGH_LOSS_COUNT; n++) {
        const own_file_info_t &info = HIGH_LOSS_FILES[n];
        const char *cardPath = working_path(info.paths);
        const bool together = card_mounted() && flash_path_of(cardPath, flashPath, sizeof(flashPath)) &&
                              !flash_copy_kept_apart(cardPath);

        for (uint8_t medium = CARD; medium <= FLASH; medium++) {
            // The card's copy waits for the card, marked
            if (!high_marked(n, medium) || (medium == CARD && !card_mounted())) {
                continue;
            }

            const char *damaged = medium == CARD ? cardPath : flashPath;
            const char *good = medium == CARD ? flashPath : cardPath;
            const bool other = together && !high_marked(n, 1 - medium);
            const bool done = other && repair_own_copy(damaged, good, info);

            mark_high(n, medium, !done);
            *repaired += done ? 1 : 0;
            *failed += done ? 0 : 1;
        }
    }
}

// The points no route holds freed, and the count of free slots set right, on both media; after the copies are repaired
static void tidy_route_lists(int *repaired, int *failed) {
    RouteFile routes = RouteFile(MAIN_ROUTES);
    route_walk_t walk;

    if (!routesToTidy) {
        return;
    }

    const bool tidied = routes.begin() && routes.walk(&walk, true);
    routes.end();

    routesToTidy = !tidied;
    *repaired += tidied ? 1 : 0;
    *failed += tidied ? 0 : 1;
}

// Through a library, so that the index follows: the navigator's, or in the self test one of its own files
static uint32_t remove_from_library(WaypointLibrary &library, const uint32_t *slots, const uint32_t count) {
    uint32_t removed = 0;

    for (uint32_t n = 0; n < count; n++) {
        removed += library.remove(slots[n]) ? 1 : 0;
    }

    return removed;
}

static uint32_t remove_in_test_library(const uint32_t *slots, const uint32_t count) {
    WaypointLibrary library;
    library.initialise();

    return remove_from_library(library, slots, count);
}

// The route-only waypoints no route names deleted, after the lists are tidied, which may let go of some
static void delete_unused_route_only(int *repaired, int *failed) {
    uint32_t *unused = nullptr;
    uint32_t count = 0;

    if (!routeOnlyUnused) {
        return;
    }

    const bool looked = find_unused_route_only(&unused, &count);
    const bool selfTest = working_path(MAIN_WAYPOINTS) != MAIN_WAYPOINTS.navigator;
    const uint32_t removed = !looked ? 0 : selfTest ? remove_in_test_library(unused, count)
                                                    : remove_from_library(waypointLibrary, unused, count);
    free(unused);

    const bool done = looked && removed == count;
    routeOnlyUnused = !done;
    *repaired += done ? 1 : 0;
    *failed += done ? 0 : 1;

    if (done) {
        LOG_STATUS("Routes: %lu route-only waypoints no route names, deleted", (unsigned long) removed);
    }
}

void repair_own_copies(int *repaired, int *failed, int *startedOver) {
    delete_lost_files(startedOver, failed);
    repair_high_loss(repaired, failed);
    tidy_route_lists(repaired, failed);
    delete_unused_route_only(repaired, failed);

    // A low-loss file not sound has no other copy: counted as not repaired
    for (const bool damaged : ownDamaged) {
        *failed += damaged ? 1 : 0;
    }

    repair_history(repaired, failed, startedOver);
}
