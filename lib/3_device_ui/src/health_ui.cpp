#include "device_ui.h"
#include <records.h>
#include <system_store.h>
#include <file_check.h>

/*
 * The health screen: what the system store holds of the device, of each medium and of every copy of the data files,
 * the navigator's, in pages of six lines. the arrows and - and = turn the pages; Esc leaves
 */

// The distinct file types of DATA_FILES, in their order: a background type once, for all its collections' files
static constexpr uint8_t count_data_types(const uint8_t slot = 0) {
    return slot == DATA_FILE_COUNT ? 0 : (DATA_FILES[slot].number == 0 ? 1 : 0) + count_data_types(slot + 1);
}

static constexpr uint8_t DATA_TYPE_COUNT = count_data_types();
static constexpr uint8_t TYPE_LINES = SCREEN_LINES - 2;    // Under the heading and the columns' names
static constexpr uint8_t TYPE_PAGES_FIRST = 4;
static constexpr uint8_t TYPE_PAGES = (DATA_TYPE_COUNT + TYPE_LINES - 1) / TYPE_LINES;
static constexpr uint8_t COPY_PAGES_FIRST = TYPE_PAGES_FIRST + TYPE_PAGES;
static constexpr uint8_t COPY_LINES = SCREEN_LINES - 1;
static constexpr uint8_t COPY_COUNT = DATA_FILE_COUNT * DATA_COPIES;
static constexpr uint8_t COPY_PAGES = (COPY_COUNT + COPY_LINES - 1) / COPY_LINES;
static constexpr uint8_t HEALTH_PAGES = COPY_PAGES_FIRST + COPY_PAGES;

// Short names of the file types, for a line of the page by type
static const char *data_type_label(const uint8_t fileType) {
    switch (fileType) {
        case FILE_TYPE_SOLAR_EPHEMERIS:
            return "Planets";
        case FILE_TYPE_STAR_CATALOGUE:
            return "Star cat";
        case FILE_TYPE_STAR_POSITIONS:
            return "Stars";
        case FILE_TYPE_SOLAR_CATALOGUE:
            return "Solar cat";
        case FILE_TYPE_JUPITER_ECLIPSES:
            return "Eclipses";
        case FILE_TYPE_MAGNETIC_MODEL:
            return "Magnetic";
        case FILE_TYPE_BACKGROUND_WAYPOINTS:
            return "Places";
        case FILE_TYPE_BACKGROUND_INDEX:
            return "Name idx";
        case FILE_TYPE_BACKGROUND_LOCATION_INDEX:
            return "Loc idx";
        case FILE_TYPE_BACKGROUND_LOCATION_LISTS:
            return "Loc lists";
        default:
            return "?";
    }
}

// The short name of a data file, for a line of the copies page: a master's by its type, a collection's file by the
// collection's label, Light idx
static void data_file_label(const uint8_t slot, char *label, const size_t size) {
    const data_file_t &file = DATA_FILES[slot];
    const char *kind = file.fileType == FILE_TYPE_BACKGROUND_INDEX ? " idx" :
                       file.fileType == FILE_TYPE_BACKGROUND_LOCATION_INDEX ? " loc" :
                       file.fileType == FILE_TYPE_BACKGROUND_LOCATION_LISTS ? " lst" : "";

    snprintf(label, size, "%s%s", file.label[0] != 0 ? file.label : data_type_label(file.fileType),
             file.label[0] != 0 ? kind : "");
}

// The totals of every copy of every data file
typedef struct health_totals_t {
    uint32_t firstReadsFailed;
    uint32_t readsAgainFailed;
    uint32_t recordsRepaired;
    uint32_t repairsFailed;
    uint32_t outOfOrder;
    uint32_t marked;            // Damaged now, waiting for repair
    uint32_t lastCheckBoot;     // The latest file check of any copy, 0 if none
    uint32_t lastCheckBad;      // Copies that latest check found not sound
} health_totals_t;

static health_totals_t health_totals() {
    health_totals_t totals = {};

    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            const copy_health_t &health = navigator_file_health(slot, copy);
            totals.firstReadsFailed += health.firstReadsFailed;
            totals.readsAgainFailed += health.readsAgainFailed;
            totals.recordsRepaired += health.recordsRepaired;
            totals.repairsFailed += health.repairsFailed;
            totals.outOfOrder += health.outOfOrder ? 1 : 0;
            totals.marked += health.damaged ? 1 : 0;
            totals.lastCheckBoot = health.lastCheckBoot > totals.lastCheckBoot ? health.lastCheckBoot
                                                                                 : totals.lastCheckBoot;
        }
    }

    // Of the copies the latest check looked at, those not sound
    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            const copy_health_t &health = navigator_file_health(slot, copy);
            const bool checkedLast = totals.lastCheckBoot > 0 && health.lastCheckBoot == totals.lastCheckBoot;
            totals.lastCheckBad += checkedLast && !health.lastCheckSound ? 1 : 0;
        }
    }

    return totals;
}

// The copies of the own files kept in copies, marked to be rebuilt: the bits of their marks
static uint8_t own_marked(const uint8_t slot) {
    uint8_t count = 0;

    for (uint8_t copy = 0; copy < MOST_OWN_COPIES; copy++) {
        count += navigator_own_marks(slot) >> copy & 1;
    }

    return count;
}

static uint32_t own_copies_marked_count() {
    uint32_t count = 0;

    for (uint8_t slot = 0; slot < MULTI_COPY_COUNT; slot++) {
        count += own_marked(slot);
    }

    return count;
}

static const char *own_file_label(const uint8_t fileType) {
    switch (fileType) {
        case FILE_TYPE_RESULTS:
            return "Results";
        case FILE_TYPE_RESULT_OBSERVATIONS:
            return "Res. obs.";
        case FILE_TYPE_RESULT_INTERCEPTS:
            return "Res. int.";
        case FILE_TYPE_WAYPOINTS:
            return "Waypoints";
        case FILE_TYPE_ROUTES:
            return "Routes";
        case FILE_TYPE_TIME_LOG:
            return "Time log";
        default:
            return "?";
    }
}

// Each own file kept in copies: OK, or how many of its copies are marked to be rebuilt
static void show_own_copies() {
    screen.printf("Health 3/%u: own files\n", (unsigned) HEALTH_PAGES);

    for (uint8_t slot = 0; slot < MULTI_COPY_COUNT; slot++) {
        const uint8_t marked = own_marked(slot);
        const char *end = slot + 1 < MULTI_COPY_COUNT ? "\n" : "";

        if (marked == 0) {
            screen.printf("%-10s OK%s", own_file_label(MULTI_COPY_TYPES[slot]), end);
            continue;
        }

        screen.printf("%-10s %u to fix%s", own_file_label(MULTI_COPY_TYPES[slot]), (unsigned) marked, end);
    }
}

static void show_device(const health_totals_t &totals) {
    const device_record_t &record = device_record();

    screen.printf("Health 1/%u: device\n", (unsigned) HEALTH_PAGES);
    // The card's misreads first: the overall indicator, to look out for a sudden increase
    if (card_mounted()) {
        screen.printf("Card misreads %lu\n", (unsigned long) medium_misreads(MEDIUM_CARD));
    } else {
        screen.println("No card: flash only");
    }
    screen.printf("Boot %lu, %lu no card\n", (unsigned long) record.boots,
                          (unsigned long) record.bootsWithoutCard);

    // Each at its boot, the device's only clock; never shown as boot 0
    const bool tested = record.selfTestBoot > 0;
    const bool testSound = record.selfTestFailed == 0;
    const bool checked = totals.lastCheckBoot > 0;

    if (!tested) {
        screen.println("Self test: never");
    }

    if (tested) {
        screen.printf("Test b%lu: %lu %s\n", (unsigned long) record.selfTestBoot,
                              (unsigned long) (testSound ? record.selfTestPassed : record.selfTestFailed),
                              testSound ? "OK" : "BAD");
    }

    if (!checked) {
        screen.println("File check: never");
    }

    if (checked) {
        screen.printf("Check b%lu: %lu bad\n", (unsigned long) totals.lastCheckBoot,
                              (unsigned long) totals.lastCheckBad);
    }

    // The last line without a newline, which would scroll the heading off
    screen.printf("Marked for repair %lu", (unsigned long) (totals.marked + own_copies_marked_count()));
}

// Each medium's misreads, kept on it: the card's go with the card
static void show_media() {
    screen.printf("Health 2/%u: media\n", (unsigned) HEALTH_PAGES);
    screen.println("Misreads: records");
    screen.println("not sound when read");

    if (card_mounted()) {
        screen.printf("Card   %lu\n", (unsigned long) medium_misreads(MEDIUM_CARD));
    } else {
        screen.println("Card   none in");
    }

    screen.printf("Flash  %lu", (unsigned long) medium_misreads(MEDIUM_FLASH));
}

static void show_reads(const health_totals_t &totals) {
    screen.printf("Health 4/%u: data reads\n", (unsigned) HEALTH_PAGES);
    screen.printf("Failed once    %lu\n", (unsigned long) totals.firstReadsFailed);
    screen.printf("Failed again   %lu\n", (unsigned long) totals.readsAgainFailed);
    screen.printf("Records fixed  %lu\n", (unsigned long) totals.recordsRepaired);
    screen.printf("Fixes failed   %lu\n", (unsigned long) totals.repairsFailed);
    screen.printf("Out of order   %lu", (unsigned long) totals.outOfOrder);
}

/*
 * The reads of every file of a type together, every copy of every collection's: failed once, failed again, records
 * fixed, fixes failed (the user, 2026-12-18: statistics by file type as well as by file). Summed from the files', so
 * that the two never disagree
 */
static void show_type(const uint8_t fileType, const char *end) {
    uint32_t once = 0;
    uint32_t again = 0;
    uint32_t fixed = 0;
    uint32_t failed = 0;

    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        for (uint8_t copy = 0; DATA_FILES[slot].fileType == fileType && copy < DATA_COPIES; copy++) {
            const copy_health_t &health = navigator_file_health(slot, copy);
            once += health.firstReadsFailed;
            again += health.readsAgainFailed;
            fixed += health.recordsRepaired;
            failed += health.repairsFailed;
        }
    }

    screen.printf("%-9s %4lu %3lu %3lu %3lu%s", data_type_label(fileType), (unsigned long) once, (unsigned long) again,
                  (unsigned long) fixed, (unsigned long) failed, end);
}

static void show_types(const uint8_t page) {
    const uint8_t first = (page - TYPE_PAGES_FIRST) * TYPE_LINES;

    screen.printf("Health %u/%u: by type\n", (unsigned) (page + 1), (unsigned) HEALTH_PAGES);
    // As the data reads page: failed once, failed again, records fixed, fixes failed
    screen.println("Reads:    once agn fix bad");

    // The type of each file numbered 0: every type once
    uint8_t type = 0;

    for (uint8_t slot = 0; slot < DATA_FILE_COUNT; slot++) {
        const bool shown = DATA_FILES[slot].number == 0 && type >= first && type < first + TYPE_LINES;
        const bool last = type + 1 == first + TYPE_LINES || type + 1 == DATA_TYPE_COUNT;

        if (shown) {
            show_type(DATA_FILES[slot].fileType, last ? "" : "\n");
        }

        type += DATA_FILES[slot].number == 0 ? 1 : 0;
    }
}

// One copy: its file, its medium and number, and what is known of it
static void show_copy(const uint8_t index, const char *end) {
    const uint8_t slot = index / DATA_COPIES;
    const uint8_t fileType = DATA_FILES[slot].fileType;
    const uint8_t copy = index % DATA_COPIES;
    const copy_health_t &health = navigator_file_health(slot, copy);
    const bool onCard = copy < DATA_SET_SD_COPIES;
    const unsigned number = onCard ? copy + 1 : copy - DATA_SET_SD_COPIES + 1;
    char label[16];
    data_file_label(slot, label, sizeof(label));

    // Marked now first; then the last check; a copy never checked shows only its reads. Background information has no
    // copy in the flash
    const char *state = !data_copy_reachable(copy) || copy >= data_file_copies(fileType) ? "--" :
                        health.damaged ? "BAD" :
                        health.lastCheckBoot == 0 ? "?" :
                        health.lastCheckSound ? "OK" : "bad";

    screen.printf("%-9s %s%u %-3s r%lu%s", label, onCard ? "SD" : "FL", number, state,
                          (unsigned long) health.firstReadsFailed, end);
}

static void show_copies(const uint8_t page) {
    const uint8_t first = (page - COPY_PAGES_FIRST) * COPY_LINES;

    screen.printf("Health %u/%u: copies\n", (unsigned) (page + 1), (unsigned) HEALTH_PAGES);

    for (uint8_t line = 0; line < COPY_LINES && first + line < COPY_COUNT; line++) {
        const bool last = line + 1 == COPY_LINES || first + line + 1 == COPY_COUNT;
        show_copy(first + line, last ? "" : "\n");
    }
}

void HealthScreen::draw() {
    screen.clearScreen();

    switch (page) {
        case 0:
            show_device(health_totals());
            break;
        case 1:
            show_media();
            break;
        case 2:
            show_own_copies();
            break;
        case 3:
            show_reads(health_totals());
            break;
        default:
            if (page < COPY_PAGES_FIRST) {
                show_types(page);
                break;
            }

            show_copies(page);
            break;
    }

    screen.update();
}

void HealthScreen::enter() {
    page = 0;
    draw();
}

bool HealthScreen::notifyCharacter(const char c) {
    if (turn_page(c, &page, HEALTH_PAGES)) {
        draw();
    }

    return false;
}
