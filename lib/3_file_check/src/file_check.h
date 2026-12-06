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

// Every file: the data files in every copy and header copy, the body index, the persistence record, the working files.
// A copy or header copy found bad is marked damaged
file_check_counts_t check_files();

// The data files only, in every copy and header copy, marking the bad ones
file_check_counts_t check_data_files();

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

// Repairs every copy and header copy marked damaged, and rebuilds the body index if the last check found it bad;
// then checks the data files again
file_repair_counts_t repair_files();


/*
 * The device's own files, on the card and in the flash (own_files.cpp): the persistence record, the working files and
 * the result log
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
    OWN_NOTHING,            // No copy to compare, or flash-only mode
    OWN_SAME,               // The same mark on both
    OWN_CARD_REFRESHED,     // The flash's was the newer
    OWN_FLASH_REFRESHED,    // The card's was the newer, or the flash had none
    OWN_KEPT_APART,         // Written by another device: both kept, the flash's apart, until the navigator chooses
    OWN_FAILED
} own_reconcile_t;

// When the card mounts: the two copies of one own file compared by their write marks, the newer copied over the older
own_reconcile_t reconcile_own_file(const own_file_info_t &info, const char *cardPath);

// Every own file, in the set in use; at startup, after the system store has set the write mark
void reconcile_own_files();

// Both copies of every own file read through; those not sound are marked, and a file with no usable copy at all is
// marked to be deleted. Returns how many are marked
int check_own_copies();

bool own_copies_marked();

// The marked copies repaired from the other medium's, line by line, counted into repaired and failed; and the files
// with no usable copy, looked at again, deleted to start over when next written, the result log's three together,
// counted into startedOver
void repair_own_copies(int *repaired, int *failed, int *startedOver);

#endif //NAVIPUTER_FILE_CHECK_H
