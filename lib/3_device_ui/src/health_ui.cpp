#include "device_ui.h"
#include <records.h>
#include <system_store.h>
#include <file_check.h>

/*
 * The health screen: what the system store holds of the device, of each medium and of every copy of the data files,
 * the navigator's, in pages of six lines. the arrows and - and = turn the pages; Esc leaves
 */

static constexpr uint8_t COPY_PAGES_FIRST = 4;
static constexpr uint8_t COPY_LINES = SCREEN_LINES - 1;
static constexpr uint8_t COPY_COUNT = DATA_FILE_COUNT * DATA_COPIES;
static constexpr uint8_t COPY_PAGES = (COPY_COUNT + COPY_LINES - 1) / COPY_LINES;
static constexpr uint8_t HEALTH_PAGES = COPY_PAGES_FIRST + COPY_PAGES;

// Short names, for a line of the copies page
static const char *data_file_label(const uint8_t fileType) {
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
        case FILE_TYPE_BACKGROUND_WAYPOINTS:
            return "Lights";
        case FILE_TYPE_BACKGROUND_INDEX:
            return "Light idx";
        case FILE_TYPE_BACKGROUND_LOCATION_INDEX:
            return "Light loc";
        case FILE_TYPE_BACKGROUND_LOCATION_LISTS:
            return "Light lst";
        default:
            return "?";
    }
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

    for (const uint8_t fileType : DATA_FILE_TYPES) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            const copy_health_t &health = navigator_copy_health(fileType, copy);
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
    for (const uint8_t fileType : DATA_FILE_TYPES) {
        for (uint8_t copy = 0; copy < DATA_COPIES; copy++) {
            const copy_health_t &health = navigator_copy_health(fileType, copy);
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

// One copy: its file, its medium and number, and what is known of it
static void show_copy(const uint8_t index, const char *end) {
    const uint8_t fileType = DATA_FILE_TYPES[index / DATA_COPIES];
    const uint8_t copy = index % DATA_COPIES;
    const copy_health_t &health = navigator_copy_health(fileType, copy);
    const bool onCard = copy < DATA_SET_SD_COPIES;
    const unsigned number = onCard ? copy + 1 : copy - DATA_SET_SD_COPIES + 1;

    // Marked now first; then the last check; a copy never checked shows only its reads. Background information has no
    // copy in the flash
    const char *state = !data_copy_reachable(copy) || copy >= data_file_copies(fileType) ? "--" :
                        health.damaged ? "BAD" :
                        health.lastCheckBoot == 0 ? "?" :
                        health.lastCheckSound ? "OK" : "bad";

    screen.printf("%-9s %s%u %-3s r%lu%s", data_file_label(fileType), onCard ? "SD" : "FL", number, state,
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
