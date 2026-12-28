#include "device_ui.h"
#include <M5Cardputer.h>
#include <SD.h>
#include <LittleFS.h>
#include <sys/stat.h>
#include <ephemeris_files.h>
#include <eclipse_calendar.h>
#include <stars_calc.h>
#include <log_destination.h>
#include <persistence.h>
#include <system_store.h>
#include <file_check.h>
#include <esp_system.h>

/*
 * Device > Maintenance: the vitals, where the log goes, and the years of the planets kept in the flash
 * (info/file-hardening.md)
 */

// The first of the card's copies, whose set the card's span is of, and the flash's copy
static constexpr uint8_t CARD_COPY = 0;
static constexpr uint8_t FLASH_COPY = DATA_SET_SD_COPIES;

// LittleFS gives a file whole blocks
static constexpr uint32_t FLASH_BLOCK = 4096;

// Kept free of the planets: the device's own files grow in the flash as well as on the card
static constexpr uint32_t FLASH_RESERVE = 256 * 1024;

static uint32_t in_blocks(const uint32_t bytes) {
    return (bytes + FLASH_BLOCK - 1) / FLASH_BLOCK * FLASH_BLOCK;
}

static uint32_t flash_free() {
    return (uint32_t) (LittleFS.totalBytes() - LittleFS.usedBytes());
}

// What a file takes, in whole blocks; 0 if it is not there
static uint32_t flash_file_blocks(const char *path) {
    struct stat status = {};
    const int found = stat(path, &status);

    return found == 0 ? in_blocks((uint32_t) status.st_size) : 0;
}

// The files of the flash set given a span, and what each takes now
static const char *const SPANNED_FILES[] = { FILE_NAME_SOLAR_EPHEMERIS, FILE_NAME_JUPITER_ECLIPSES };

// The room for the flash copies of the planets and the eclipses: what is free, what they take now, less the reserve
static uint32_t span_room() {
    char path[DATA_PATH_LENGTH];
    uint32_t room = flash_free();

    for (const char *file : SPANNED_FILES) {
        const bool pathMade = data_copy_path(FLASH_COPY, file, path, sizeof(path));
        room += pathMade ? flash_file_blocks(path) : 0;
    }

    return room > FLASH_RESERVE ? room - FLASH_RESERVE : 0;
}

// What the planets and the eclipses of a span take, in whole blocks
static uint32_t span_bytes(const uint32_t start, const uint32_t days) {
    uint32_t eclipses = 0;
    eclipseCalendar.countElsewhere(FLASH_COPY, start, days, &eclipses);

    return in_blocks(PlanetsHeader::bufferLength + EPHEMERIS_BODIES * days * PlanetsRecord::bufferLength) +
           in_blocks(EclipsesHeader::bufferLength + eclipses * EclipseRecord::bufferLength);
}

// Years from first to last, "2026" or "2026-2035"
static void format_year_range(char *text, const size_t size, const uint32_t first, const uint32_t last) {
    if (first == last) {
        snprintf(text, size, "%lu", (unsigned long) first);
        return;
    }

    snprintf(text, size, "%lu-%lu", (unsigned long) first, (unsigned long) last);
}

// The years of a span of Julian day numbers, "2026" or "2026-2035", by the dates their days begin on; "-" for none
static void format_years(char *text, const size_t size, const uint32_t start, const uint32_t days) {
    uint32_t firstYear = 0;
    uint32_t lastYear = 0;
    uint32_t month = 0;
    uint32_t day = 0;

    if (days == 0) {
        snprintf(text, size, "-");
        return;
    }

    calendar_date_of(start, &firstYear, &month, &day);
    calendar_date_of(start + days - 1, &lastYear, &month, &day);

    format_year_range(text, size, firstYear, lastYear);
}

// The years of the planets in the set of copy; "-" when none of its copies checks out, or the card is not there
static void set_years(char *text, const size_t size, const uint8_t copy) {
    uint32_t start = 0;
    uint32_t days = 0;
    solarSystemEphemeris.span(copy, &start, &days);

    format_years(text, size, start, days);
}


// ************** The navigator's choice of own files, at startup

void OwnFileChoice::draw() {
    own_choice_info_t choice = {};
    const bool described = own_choice_describe(0, &choice);

    if (!described) {
        return;
    }

    const bool otherDevice = choice.cardUsable && choice.card.device != choice.flash.device;

    screen.clearScreen();
    screen.printf("%s\n", choice.label);
    screen.printf("Newer in flash: b%lu\n", (unsigned long) choice.flash.boot);

    if (!choice.cardUsable || otherDevice) {
        screen.println(choice.cardUsable ? "Card: another device" : "Card: none usable");
    } else {
        screen.printf("Card: b%lu\n", (unsigned long) choice.card.boot);
    }

    screen.println("1: Keep the card's");
    screen.println("2: Take the flash's");
    screen.print("3: Clear both");
    screen.update();
}

// What the choice loses, and 0 to go ahead
void OwnFileChoice::ask() {
    screen.clearScreen();
    screen.println(pending == '1' ? "Keep the card's?" :
                   pending == '2' ? "Take the flash's?" : "Clear both?");
    screen.println(pending == '1' ? "The newer copy in" :
                   pending == '2' ? "The card's copy" : "Both copies");
    screen.println(pending == '1' ? "the flash is lost" : "is lost");
    screen.printBottomCorners("1: Back", pending == '1' ? "0: Card's" :
                                         pending == '2' ? "0: Flash's" : "0: Clear");
    screen.update();
}

void OwnFileChoice::enter() {
    postponed = false;
    confirming = false;
    draw();
}

bool OwnFileChoice::notifyCharacter(const char c) {
    if (confirming && c == '1') {
        confirming = false;
        draw();
        return false;
    }

    if (!confirming) {
        const bool chosen = c >= '1' && c <= '3';

        if (chosen) {
            pending = c;
            confirming = true;
            ask();
        }

        return false;
    }

    if (c != '0') {
        return false;
    }

    confirming = false;
    const own_choice_t choice = pending == '1' ? OWN_KEEP_CARD : pending == '2' ? OWN_TAKE_FLASH : OWN_CLEAR;
    const bool resolved = resolve_own_choice(0, choice);

    // Not carried out: left for the next startup, as with Esc, rather than asked again and again
    postponed = !resolved;
    draw();
    return false;
}

void OwnFileChoice::notifyEsc() {
    if (confirming) {
        confirming = false;
        draw();
        return;
    }

    LOG_STATUS("Own files: the navigator's choices left for the next startup");
    postponed = true;
}


// ************** A card of another device

void CardMerge::enter() {
    answered = false;
    agreed = false;
    seen = false;
    showingResult = false;

    screen.clearScreen();
    screen.println("Card of another");
    screen.println("device. Merge its");
    screen.println("waypoints and routes");
    screen.println("here, and write the");
    screen.println("result to the card?");
    screen.println("No: start without it");
    screen.printBottomCorners("1: No", "0: Merge");
    screen.update();
}

bool CardMerge::notifyCharacter(const char c) {
    const bool answer = !answered && (c == '0' || c == '1');

    if (answer) {
        answered = true;
        agreed = c == '0';
        LOG_STATUS("Card of another device: the navigator %s", agreed ? "merges it" : "starts without the card");
    }

    return false;
}

void CardMerge::notifyEnter() {
    seen = seen || showingResult;
}

void CardMerge::notifyEsc() {
    if (!answered) {
        answered = true;
        agreed = false;
        LOG_STATUS("Card of another device: the navigator starts without the card");
        return;
    }

    seen = seen || showingResult;
}

void CardMerge::showMerging() {
    screen.clearScreen();
    screen.println("Merging the card");
    screen.println("Waypoints and routes");
    screen.update();
}

// A file's line or two: added and updated, or NOT merged
static void print_merged(const char *label, const bool merged, const bool failed, const uint32_t added,
                         const uint32_t updated) {
    if (!merged) {
        return;
    }

    if (failed) {
        screen.printf("%s NOT merged\n", label);
        return;
    }

    screen.printf("%s: %lu added\n", label, (unsigned long) added);
    screen.printf("  %lu updated\n", (unsigned long) updated);
}

void CardMerge::showResult() {
    const own_merge_summary_t &summary = own_merge_summary();
    const bool failed = summary.waypointsFailed || summary.routesFailed || summary.compassFailed;
    showingResult = true;

    screen.clearScreen();
    screen.println(failed ? "Card merge: NOT all" : "Card merged");
    print_merged("Waypoints", summary.waypointsMerged, summary.waypointsFailed, summary.waypointsAdded,
                 summary.waypointsUpdated);
    print_merged("Routes", summary.routesMerged, summary.routesFailed, summary.routesAdded, summary.routesUpdated);
    print_merged("Compass", summary.compassMerged, summary.compassFailed, summary.compassAdded,
                 summary.compassUpdated);

    if (summary.pointsLost > 0) {
        screen.printf("%lu route points lost\n", (unsigned long) summary.pointsLost);
    }

    if (failed) {
        screen.println("Details in the log");
    }

    screen.printBottomCorners("", "Enter: go on");
    screen.update();
}


// ************** Vitals

void read_vitals(vitals_t *vitals) {
    *vitals = vitals_t();
    set_years(vitals->flashYears, sizeof(vitals->flashYears), FLASH_COPY);
    set_years(vitals->cardYears, sizeof(vitals->cardYears), CARD_COPY);
    vitals->batteryMillivolts = M5Cardputer.Power.getBatteryVoltage();
    vitals->batteryLevel = M5Cardputer.Power.getBatteryLevel();
    vitals->flashFree = flash_free();
    vitals->flashTotal = (uint32_t) LittleFS.totalBytes();
    vitals->card = card_mounted();
    vitals->cardTotal = vitals->card ? SD.totalBytes() : 0;
    vitals->cardFree = vitals->card ? SD.totalBytes() - SD.usedBytes() : 0;
}

void VitalsScreen::enter() {
    vitals_t vitals;
    read_vitals(&vitals);

    screen.clearScreen();
    screen.println("Vitals");
    screen.printf("Flash free %.2f MB\n", vitals.flashFree / 1e6);
    screen.printf("Battery %.2f V, %ld%%\n", vitals.batteryMillivolts / 1000.0, (long) vitals.batteryLevel);

    if (vitals.card) {
        screen.printf("SD free %.1f GB\n", (double) vitals.cardFree / 1e9);
    } else {
        screen.println("No SD card");
    }

    screen.printf("Planets FL %s\n", vitals.flashYears);
    // The last line without a newline, which would scroll the heading off
    screen.printf("Planets SD %s", vitals.cardYears);
    screen.update();

    LOG_STATUS("Vitals: flash %lu of %lu bytes free, battery %d mV %ld%%, card %s, planets in the flash %s, on the "
               "card %s", (unsigned long) vitals.flashFree, (unsigned long) vitals.flashTotal,
               (int) vitals.batteryMillivolts, (long) vitals.batteryLevel, vitals.card ? "mounted" : "none",
               vitals.flashYears, vitals.cardYears);
}


// ************** Logging

void LoggingChoice::draw() {
    const log_destination_t chosen = Persistence.getLogDestination();
    const log_destination_t current = current_log_destination();

    screen.clearScreen();
    screen.printf("Logging: %s\n", log_destination_name(current));
    screen.println("1: Serial");
    screen.println("2: SD, appended");
    screen.print("3: None");

    // The card chosen, and not there
    if (chosen != current) {
        screen.printf("\n%s chosen: no card", log_destination_name(chosen));
    }

    screen.update();
}

void LoggingChoice::enter() {
    draw();
}

bool LoggingChoice::notifyCharacter(const char c) {
    const bool chosen = c >= '1' && c < '1' + LOG_DESTINATIONS;

    if (!chosen) {
        return false;
    }

    choose_log_destination((log_destination_t) (c - '1'));
    draw();
    return false;
}


// ************** Flash span

void FlashSpanWizard::enter() {
    keys.clearPrompt();
    firstYear = 0;
    lastYear = 0;

    // Built from the card's copies: without them, nothing to build from
    const bool cardSpanned = card_mounted() && solarSystemEphemeris.span(CARD_COPY, &cardStart, &cardDays);

    if (!cardSpanned) {
        state = DONE;
        screen.clearScreen();
        screen.println("Flash span");
        screen.println(card_mounted() ? "No SD copy of the" : "No SD card: the");
        screen.println(card_mounted() ? "planets checks out" : "flash span is built");
        screen.print("from the SD copies");
        screen.update();
        return;
    }

    state = FIRST_YEAR;
    askYear();
}

void FlashSpanWizard::askYear() {
    char flashYears[16];
    char cardYears[16];
    set_years(flashYears, sizeof(flashYears), FLASH_COPY);
    format_years(cardYears, sizeof(cardYears), cardStart, cardDays);

    screen.clearScreen();
    screen.println("Flash span: planets");
    screen.printf("SD    %s\n", cardYears);
    screen.printf("Flash %s\n", flashYears);

    if (state == LAST_YEAR) {
        screen.printf("First %lu\n", (unsigned long) firstYear);
    }

    screen.print(state == FIRST_YEAR ? "First year?" : "Last year?");
    screen.update();
}

bool FlashSpanWizard::notifyCharacter(const char c) {
    const bool typing = state == FIRST_YEAR || state == LAST_YEAR;

    // Asked to confirm: 0 builds, 1 leaves the flash as it was, other keys nothing
    if (state == CONFIRM) {
        if (c == '0') {
            build();
        }

        if (c == '1') {
            leave();
        }

        return false;
    }

    // Done: the outcome, read as a message is, and any key leaves
    if (!typing) {
        leave();
        return false;
    }

    return c >= '0' && c <= '9';
}

// A year typed goes on; nothing typed, nothing. Enter does not answer the question
void FlashSpanWizard::notifyEnter() {
    const bool typing = state == FIRST_YEAR || state == LAST_YEAR;

    if ((typing && keys.text()[0] == 0) || state == CONFIRM) {
        return;
    }

    const uint32_t typed = (uint32_t) strtoul(keys.text(), nullptr, 10);
    keys.clearPrompt();

    switch (state) {
        case FIRST_YEAR:
            firstYear = typed;
            state = LAST_YEAR;
            askYear();
            break;
        case LAST_YEAR:
            lastYear = typed;
            checkSpan();
            break;
        default:
            leave();
            break;
    }
}

// The years within the card's span, and the room for them in the flash; asks to confirm if so
void FlashSpanWizard::checkSpan() {
    char cardYears[16];
    char chosen[24];
    format_years(cardYears, sizeof(cardYears), cardStart, cardDays);
    format_year_range(chosen, sizeof(chosen), firstYear, lastYear);

    const bool ordered = firstYear > 0 && lastYear >= firstYear;
    // From the day number of the first year's first date to that of the next year after the last, as NaviMeris spans
    spanStart = ordered ? julian_day_number(firstYear, 1, 1) : 0;
    spanDays = ordered ? julian_day_number(lastYear + 1, 1, 1) - spanStart : 0;

    const bool withinCard = ordered && spanStart >= cardStart && spanStart + spanDays <= cardStart + cardDays &&
                            spanDays <= UINT16_MAX;
    const uint32_t needed = withinCard ? span_bytes(spanStart, spanDays) : 0;
    const uint32_t room = span_room();

    state = DONE;
    screen.clearScreen();
    screen.println("Flash span");

    if (!withinCard) {
        screen.printf("%s is not\n", chosen);
        screen.printf("within the SD's\n%s", cardYears);
        screen.update();
        return;
    }

    screen.printf("%s needs\n", chosen);
    screen.printf("%lu KB, room %lu KB\n", (unsigned long) (needed / 1024), (unsigned long) (room / 1024));

    if (needed > room) {
        screen.print("No room in the flash");
        screen.update();
        return;
    }

    state = CONFIRM;
    screen.printBottomCorners("1: Keep", "0: Build");
    screen.update();
}

void FlashSpanWizard::build() {
    state = DONE;
    screen.clearScreen();
    screen.println("Flash span");
    char chosen[24];
    format_year_range(chosen, sizeof(chosen), firstYear, lastYear);

    screen.printf("Building %s\n", chosen);
    screen.println("Some seconds a year");
    screen.print("Details in the log");
    screen.update();

    LOG_STATUS("Flash span: the planets and eclipses of %lu to %lu, %lu days, rebuilding the flash copy from the card's",
               (unsigned long) firstYear, (unsigned long) lastYear, (unsigned long) spanDays);
    const unsigned long started = millis();
    const bool planetsBuilt = solarSystemEphemeris.respan(FLASH_COPY, spanStart, (uint16_t) spanDays);
    const bool eclipsesBuilt = eclipseCalendar.respan(FLASH_COPY, spanStart, (uint16_t) spanDays);
    const bool built = planetsBuilt && eclipsesBuilt;
    const unsigned long seconds = (millis() - started) / 1000;
    save_system_store();

    if (!built) {
        LOG_ERROR("ER0901", "Flash span %lu to %lu: planets %s, eclipses %s; the file check finds what is left",
                  (unsigned long) firstYear, (unsigned long) lastYear, planetsBuilt ? "built" : "not all sound",
                  eclipsesBuilt ? "built" : "not all sound");
    }

    LOG_STATUS("Flash span: %s, %lu s", built ? "built" : "not all built", seconds);

    char flashYears[16];
    set_years(flashYears, sizeof(flashYears), FLASH_COPY);

    screen.clearScreen();
    screen.println(built ? "Flash span: built" : "Flash span: NOT ALL");
    screen.printf("Planets FL %s\n", flashYears);
    screen.printf("In %lu s\n", seconds);
    screen.print(built ? "Every record sound" : "Run File check");
    screen.update();
}


// ************** Format flash

bool FormatFlash::ask(char *text, const size_t size) {
    if (!card_mounted()) {
        snprintf(text, size, "Format flash\nNot without the card:\nthe flash is made\nagain from it");
        return false;
    }

    // A flash that mounts holds what the device needs: repaired file by file (Health), never formatted whole
    if (flash_mounted()) {
        snprintf(text, size, "Format flash\nIt mounts and holds\nwhat the device\nneeds: not to be\nformatted. Damage:\nHealth > File check");
        return false;
    }

    snprintf(text, size, "Format flash?\nIt does not mount\nAll on it lost, made\nagain from the card\nafter a restart");
    return true;
}

void FormatFlash::act() {
    screen.clearScreen();
    screen.println("Format flash");
    screen.println("Formatting");
    screen.print("Then a restart");
    screen.update();

    // What the device knows of itself, on the card as well, from which the startup takes it back
    save_system_store();
    LOG_STATUS("Format flash: the navigator's choice; formatting the flash data partition");
    const unsigned long started = millis();
    const bool formatted = LittleFS.format();

    if (!formatted) {
        LOG_ERROR("ER0904", "Format flash: the partition could not be formatted");
        screen.message.show(parent, "Format flash\nNOT formatted\nDetails in the log");
        return;
    }

    LOG_STATUS("Format flash: formatted in %lu ms; restarting to make it again from the card", millis() - started);
    delay(500);
    esp_restart();
}
