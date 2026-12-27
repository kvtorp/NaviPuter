//
// The file check and file repair (info/file-hardening.md): every file read through, every copy of the data files on
// its own, damaged copies marked (copy_health in records.h), and the marked ones repaired from the others. Used by
// the menu (Device > File check, File repair) and by the self test. The details go to Serial
//

#ifndef NAVIPUTER_FILE_CHECK_H
#define NAVIPUTER_FILE_CHECK_H
#include <stdint.h>
#include <records.h>

typedef enum {
    FILE_CHECK_OK,
    FILE_CHECK_ABSENT,  // Not present, and allowed to be
    FILE_CHECK_BAD
} file_check_t;

// The outcome of the file check, a count per verdict. The working files, which the device makes itself, may be
// absent; one that is bad, such as one written before a change of its layout, is started over when next used
typedef struct file_check_counts_t {
    int ok = 0;
    int absent = 0;
    int bad = 0;
    int workingBad = 0;     // Of the bad ones, the working files
    int copiesBad = 0;      // Of the bad ones, copies and header copies of the data files
    int bodyIndexBad = 0;   // Of the bad ones, the body index
    int userBad = 0;        // Of the bad ones, the navigator's own files: the working files and the persistence record
    int ownCopiesBad = 0;   // Copies of the device's own files, the card's or the flash's, not sound (check_own_copies)
} file_check_counts_t;

/*
 * Told each file's verdict as the checks below reach it, its label, its path and the verdict, for a view that shows
 * them as they come, as the web view does (todo 4, info/web-view.md); nullptr tells nothing. The reason of a bad one is
 * in the log, as always
 */
typedef void (*file_check_reporter_t)(const char *label, const char *path, file_check_t verdict);
void set_file_check_reporter(file_check_reporter_t reporter);

// Told as each file's check begins, its label and path, before its verdict: for a view that shows the file being read
// (info/web-view.md); nullptr tells nothing
typedef void (*file_check_starting_t)(const char *label, const char *path);
void set_file_check_starting(file_check_starting_t starting);

// Every file the navigation needs: the data files in every copy and header copy, the body index, the persistence
// record, the working files. Not the background information (check_background_files). A copy or header copy found bad
// is marked damaged
file_check_counts_t check_files();

// The data files only, in every copy and header copy, marking the bad ones
file_check_counts_t check_data_files();

// The background information alone, the collections' files in every copy and header copy on the card, marking the bad
// ones. Apart from check_files, as it is most of the reading and none of the navigation (the user, 2026-12-18): the
// essentials are checked often and quickly, the background when there is time. None while the self test's own copies
// stand in, as they hold no background
file_check_counts_t check_background_files();

// One planet file on its own, as the file check reads a copy, for the self test: the joins broken into joinsBroken
file_check_t check_planet_file(const char *label, const char *path, uint32_t *joinsBroken);

// One body index on its own, for the self test: the count of names in its header into matchCount
file_check_t check_index_file(const char *label, const char *path, uint32_t *matchCount);

// What file repair did
typedef struct file_repair_counts_t {
    int copiesRepaired = 0;
    int copiesFailed = 0;
    int headerSetsRepaired = 0;     // Sets whose damaged header copies were all written afresh
    int headerSetsFailed = 0;
    int bodyIndexRebuilt = 0;
    int userFilesDamaged = 0;       // Found bad by the last check, as the card's copy was read
    int ownCopiesRepaired = 0;      // Copies of the device's own files repaired from the other medium's
    int ownCopiesFailed = 0;
    int ownFilesStartedOver = 0;    // Own files with no usable copy, deleted: what they held is lost
    int copiesStillBad = 0;         // Checked again after the repair, joins included
} file_repair_counts_t;

// Whether anything is marked for repair: a copy or header copy of a data file, or the body index
bool files_marked();

/*
 * At startup, with the card and the flash both mounted: each master missing from the flash, as on a new or formatted
 * flash, marked damaged, so that the way in offers the file check and its repair, which make the flash set again from
 * the card's (the user, 2026-12-23). Without the card there is nothing to make it from, and nothing is marked
 */
void mark_missing_flash_copies();

// Repairs every copy and header copy marked damaged, and rebuilds the body index if the last check found it bad;
// then checks the data files again
file_repair_counts_t repair_files();


/*
 * The device's own files, by their storage class (own_files.cpp, info/file-hardening.md): the persistence record and
 * the working lists in one copy, on the card, or in the flash without it; the result log on the card in copies, and in
 * the flash its last result, and what was written without the card
 */
typedef struct own_file_info_t {
    const char *label;
    uint8_t fileType;
    working_path_t paths;       // On the card; the flash copy is the same path under /flash/
    size_t headerSize;
    size_t recordSize;
} own_file_info_t;

// The own file of a file type; nullptr if there is none
const own_file_info_t *own_file(uint8_t fileType);

typedef enum {
    OWN_NOTHING,            // No flash copy, or flash-only mode
    OWN_FLASH_DELETED,      // The flash's copy, left from a time without the card, deleted
    OWN_TO_CHOOSE,          // A low-loss file newer in the flash: kept apart until the navigator chooses
    OWN_SAME,               // A high-loss file: the same write mark on both
    OWN_CARD_REFRESHED,     // A high-loss file: the flash's the newer, copied over the card's
    OWN_FLASH_REFRESHED,    // A high-loss file: the card's the newer, or the flash had none, copied over the flash's
    OWN_MERGED,             // A high-loss file of another device on the card: merged into the flash's, and copied back
    OWN_FAILED
} own_reconcile_t;

// When the card mounts: the flash's copy of a file kept in one copy, deleted, or kept apart for the navigator's choice
own_reconcile_t reconcile_own_file(const own_file_info_t &info, const char *cardPath);

/*
 * The high-loss files, kept on both media (the waypoints): when the card mounts, the newer copy of the same device
 * over the older, by the write mark; a card of another device merged into the flash's, which keeps this device's
 * numbering, and the result copied back over the card. A merge that cannot be done keeps the flash's apart
 */
const own_file_info_t *high_loss_file(uint8_t fileType);
own_reconcile_t reconcile_high_loss_file(const own_file_info_t &info, const char *cardPath);

/*
 * Whether the card holds a high-loss file of another device, beside this device's in the flash: the startup would merge
 * it, and write the result back to the card. Asked before the card is used at all
 */
bool own_merge_pending();

// What the merges at the last startup did, to be shown to the navigator
typedef struct own_merge_summary_t {
    bool waypointsMerged = false;
    bool routesMerged = false;
    bool waypointsFailed = false;   // Not merged, or not written back to the card: the flash's kept apart, or the card's
    bool routesFailed = false;
    uint32_t waypointsAdded = 0;
    uint32_t waypointsUpdated = 0;
    uint32_t routesAdded = 0;
    uint32_t routesUpdated = 0;
    uint32_t pointsLost = 0;        // Route points whose waypoints were among neither device's
    bool compassMerged = false;
    bool compassFailed = false;
    uint32_t compassAdded = 0;
    uint32_t compassUpdated = 0;
} own_merge_summary_t;

const own_merge_summary_t &own_merge_summary();

/*
 * Every own file, in the set in use; at startup, after the system store has set the write mark, before any is opened:
 * the flash's copies seen to, the flash's body index deleted, and the results in the flash added to the card's history
 */
void reconcile_own_files();

/*
 * The navigator's choice, at startup, for each low-loss file whose flash copy is newer than the card's, as after a
 * voyage without the card: keep the card's, take the flash's, or clear both. Until chosen, the card's is used and the
 * flash's kept apart
 */
typedef enum {
    OWN_KEEP_CARD,
    OWN_TAKE_FLASH,
    OWN_CLEAR
} own_choice_t;

typedef struct own_choice_info_t {
    const char *label;
    bool cardUsable;        // The card's copy has a sound header; its mark is then card
    write_mark_t card;
    write_mark_t flash;
} own_choice_info_t;

uint8_t own_choices_pending();

// The n-th choice waiting, from 0; false if there is none
bool own_choice_describe(uint8_t n, own_choice_info_t *choice);

// Carries out the navigator's choice for the n-th: the flash's copy is gone afterwards. False if it could not be done
bool resolve_own_choice(uint8_t n, own_choice_t choice);

// Every own file read through, every copy of the result log; those not sound are marked, and a file with no usable
// copy is marked to be deleted. Returns how many are marked
int check_own_copies();

bool own_copies_marked();

// The result log's marked copies on the card repaired from the soundest, line by line, counted into repaired and
// failed; and the files with no usable copy, looked at again, deleted to start over when next written, the result
// log's three together, counted into startedOver
void repair_own_copies(int *repaired, int *failed, int *startedOver);

#endif //NAVIPUTER_FILE_CHECK_H
