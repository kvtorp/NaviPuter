#include <Arduino.h>

#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include <M5GFX.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_ota_ops.h>
#include <screen.h>
#include <serial_files.h>
#include <menus.h>

#include <persistence.h>
#include <log_destination.h>
#include <device_clock.h>
#include <index.h>
#include <body_index.h>
#include <waypoint_library.h>
#include <system_store.h>
#include <file_check.h>
#include <device_ui.h>
#include <web_server.h>

/*
 * The main task's stack, 8 KB by default: the route merge of the file check's self test overflowed it now and then, an
 * interrupt at its deepest point (2026-12-28). 12 KB, from the heap at boot; the self test logs what is left unused
 */
SET_LOOP_TASK_STACK_SIZE(12 * 1024);

#define SD_SPI_SCK_PIN 40
#define SD_SPI_MISO_PIN 39
#define SD_SPI_MOSI_PIN 14
#define SD_SPI_CS_PIN 12

// The flash data partition (partitions.csv), in LittleFS, mounted at /flash: the flash copies of the data files, the
// ones that survive losing the card (info/file-hardening.md)
#define FLASH_PARTITION "spiffs"
#define FLASH_BASE_PATH "/flash"
#define FLASH_MAX_OPEN_FILES 10

// LittleFS keeps its superblock in its first two blocks; a partition never written holds only erased bytes there
#define FLASH_SUPERBLOCK_BYTES (2 * 4096)

M5Canvas canvas(&M5Cardputer.Display);

/*
 * True when the partition holds only erased bytes where LittleFS keeps its superblock: never written, so nothing can be
 * lost by formatting it. False when it holds anything, or cannot be read.
 */
static bool flash_never_written(const esp_partition_t *partition) {
    uint8_t block[256];

    for (size_t offset = 0; offset < FLASH_SUPERBLOCK_BYTES; offset += sizeof(block)) {
        const esp_err_t readResult = esp_partition_read(partition, offset, block, sizeof(block));
        if (readResult != ESP_OK) {
            return false;
        }

        for (const uint8_t byte : block) {
            if (byte != 0xFF) {
                return false;
            }
        }
    }

    return true;
}

/*
 * Mounts the flash data partition at /flash. A partition never written, as on a new device, is formatted first. One
 * that holds data and does not mount is left as it is, and reported: formatting it would destroy what a repair might
 * still recover, and that is the navigator's decision, not the boot's.
 */
static bool mount_flash() {
    const bool flashMounted = LittleFS.begin(false, FLASH_BASE_PATH, FLASH_MAX_OPEN_FILES, FLASH_PARTITION);
    if (flashMounted) {
        LOG_STATUS("Flash mounted at %s, %u of %u bytes used", FLASH_BASE_PATH, (unsigned) LittleFS.usedBytes(),
                   (unsigned) LittleFS.totalBytes());
        return true;
    }

    const esp_partition_t *partition =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, FLASH_PARTITION);
    if (partition == nullptr) {
        LOG_ERROR("ER0711", "No flash data partition labelled %s", FLASH_PARTITION);
        return false;
    }

    if (!flash_never_written(partition)) {
        LOG_ERROR("ER0712", "Flash data partition does not mount, and holds data: left as it is");
        return false;
    }

    LOG_STATUS("Flash data partition never written: formatting");
    const bool flashFormatted = LittleFS.begin(true, FLASH_BASE_PATH, FLASH_MAX_OPEN_FILES, FLASH_PARTITION);
    if (!flashFormatted) {
        LOG_ERROR("ER0713", "Flash data partition could not be formatted and mounted");
        return false;
    }

    LOG_STATUS("Flash formatted and mounted at %s, %u bytes", FLASH_BASE_PATH, (unsigned) LittleFS.totalBytes());
    return true;
}

/*
 * Mounts the card at /sd, never formatting it: a card that does not mount, its file table damaged or not FAT at all, is
 * left as it is (the user, 2026-12-23), as the flash is. Tried at 25 MHz, then at 4 MHz, the safe floor of SPI mode,
 * where a worn card or a poor contact may still answer
 */
static bool mount_card() {
    static constexpr uint32_t CARD_CLOCKS[] = { 25000000, 4000000 };
    static constexpr bool NEVER_FORMAT = false;

    for (const uint32_t clock : CARD_CLOCKS) {
        const bool mounted = SD.begin(SD_SPI_CS_PIN, SPI, clock, "/sd", 20, NEVER_FORMAT);

        if (mounted) {
            LOG_STATUS("Card mounted at %lu MHz", (unsigned long) (clock / 1000000));
            return true;
        }

        LOG_ERROR("ER0715", "Card did not mount at %lu MHz", (unsigned long) (clock / 1000000));
        SD.end();
    }

    return false;
}

/*
 * The low-loss files newer in the flash than on the card, as after a voyage without it: the navigator chooses what
 * becomes of each before any is opened. Esc leaves them for the next startup
 */
static void choose_own_files() {
    static OwnFileChoice choice;

    if (own_choices_pending() == 0) {
        return;
    }

    screen.restoreLayout();
    keys.setRoot(&choice);
    choice.open(&choice);

    while (own_choices_pending() > 0 && !choice.postponed) {
        M5Cardputer.update();
        keys.update();
    // What an open page keeps running, as the web view its server
    Page::serviceOpen(keys.current());
    }
}

/*
 * A card holding another device's waypoints or routes: the navigator asked before anything of it is used. False if
 * the device is to start without the card
 */
static CardMerge cardMerge;

static bool card_agreed(const bool pending) {
    if (!pending) {
        return true;
    }

    screen.restoreLayout();
    keys.setRoot(&cardMerge);
    cardMerge.open(&cardMerge);

    while (!cardMerge.answered) {
        M5Cardputer.update();
        keys.update();
    }

    return cardMerge.agreed;
}

// What the merge did, until the navigator has read it
static void show_merge_result() {
    cardMerge.showResult();

    while (!cardMerge.seen) {
        M5Cardputer.update();
        keys.update();
    }
}

// Why the device started, and which build: a crash or a watchdog is an error, and its core dump is decoded against
// the build of that id (tools/keep_elf.py)
static void log_start_reason() {
    const esp_reset_reason_t reason = esp_reset_reason();
    char build[17] = {};
    esp_ota_get_app_elf_sha256(build, sizeof(build));

    const bool crashed = reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT ||
                         reason == ESP_RST_WDT || reason == ESP_RST_BROWNOUT;

    if (crashed) {
        LOG_ERROR("ER0714", "Started after a %s, reset reason %d; build %s, core dump in its partition",
                  reason == ESP_RST_PANIC ? "crash" : reason == ESP_RST_BROWNOUT ? "brownout" : "watchdog",
                  (int) reason, build);
        return;
    }

    LOG_STATUS("Started, reset reason %d; build %s", (int) reason, build);
}

/*
 * The web view's own boot (web_boot_marked): the card and the flash mounted, the settings read, and the web view the
 * only page. Nothing is merged, reconciled or built: the files are only read, and the heap is left to WiFi. A card of
 * another device is served, but not used for the device's own files
 */
static void start_web_view(const bool cardMounted) {
    static WebView web(true);

    set_card_mounted(cardMounted && !own_merge_pending());
    system_store_begin();
    setup_persistence();
    load_now();
    // Before WiFi takes the heap: an index that does not match its file is rebuilt in memory now
    waypointLibrary.initialise();
    apply_night_mode();
    apply_log_destination();
    log_start_reason();
    LOG_STATUS("Started for the web view, heap %u bytes free", (unsigned) ESP.getFreeHeap());

    web.helpNote = "Join the WiFi\nshown, then open\nthe address in a\nbrowser. Esc turns\nWiFi off and\nrestarts the device";
    screen.restoreLayout();
    keys.setRoot(&web);
    web.open(&web);
}

#if NAVIPUTER_SERIAL_KEYS
// A call to the user from the PC, SAY over Serial: a debug build only
static AttentionScreen attention;

static void say_attention(const char *text, const bool sound) {
    attention.show(text, sound);
}

/*
 * Up to 3 s for the PC to open the port again after a reset: done once it reads (HWCDC's connected, a host taking
 * what is written), or once the USB has seen no host for the first 200 ms, the time its first frames take
 */
static void wait_for_serial() {
    static constexpr uint32_t LONGEST_MS = 3000;
    static constexpr uint32_t HOST_SEEN_MS = 200;
    const uint32_t start = millis();

    while (millis() - start < LONGEST_MS) {
        const bool noHost = millis() - start > HOST_SEEN_MS && !HWCDC::isPlugged();

        if (Serial || noHost) {
            return;
        }

        delay(10);
    }
}
#endif

void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);

    WiFi.mode(WIFI_OFF);

    Serial.begin(115200);

#if NAVIPUTER_SERIAL_KEYS
    // Debug builds: time for the PC to reconnect after a reset, so that the startup lines are not lost; ended as soon
    // as it reads, and not taken at all without a PC on the USB, as on a charger or a battery
    wait_for_serial();
    // and files to and from the card over Serial, from the start, the startup questions included
    keys.setSerialCommand(serial_file_command);
    serial_files_on_say(say_attention);
#endif

    SPI.begin(SD_SPI_SCK_PIN, SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_CS_PIN);
    const bool cardMounted = mount_card();

    if (!cardMounted) {
        LOG_ERROR("ER0710", "Card failed, or not present");
    }
    const bool flashMounted = mount_flash();

    // A flash new or formatted holds not even its own folder, which everything written there needs: made here,
    // before the system store, the waypoints or the result log write to it (logged where it fails)
    if (flashMounted) {
        make_parent_folders(FLASH_BASE_PATH "/navi/");
    }
    set_flash_mounted(flashMounted);
    screen.init(&canvas);

    if (web_boot_marked()) {
        start_web_view(cardMounted);
        return;
    }

    /*
     * The decision point of the whole device: without the card, flash-only mode (info/file-hardening.md). A card of
     * another device is used only if the navigator agrees to merge it
     */
    const bool merging = cardMounted && own_merge_pending();
    const bool cardUsed = cardMounted && card_agreed(merging);
    set_card_mounted(cardUsed);
    system_store_begin();
    // An empty flash, new or formatted, is made again from the card: what is missing of it marked for the file check
    mark_missing_flash_copies();

    // The device's own files, before any is opened: the flash's copies seen to, by their storage class, and the
    // navigator's choice where a low-loss file is newer in the flash
    if (merging && cardUsed) {
        cardMerge.showMerging();
    }

    reconcile_own_files();

    if (merging && cardUsed) {
        show_merge_result();
    }

    choose_own_files();

    LOG_STATUS("Starting init");
    setup_persistence();
    // The screen as the navigator left it: red at night
    apply_night_mode();
    // The log where the navigator chose, from here on; until here, the default
    apply_log_destination();
    log_start_reason();
    load_now();
    // Without the card, said on the screen while the flash's files are opened
    if (!cardUsed) {
        screen.restoreLayout();
        screen.println("Starting without");
        screen.print("the card");
        screen.update();
    }

    BodyIndex.initialise();
    BodyIndex.keepFlashCopy();
    waypointLibrary.initialise();
    Page *root = getRootMenu();
    keys.setRoot(root);
    root->open(root);
#if NAVIPUTER_SERIAL_KEYS
    LOG_STATUS("Serial keys on: characters from Serial are pressed as keys. A debug build, never a release");
#endif
    LOG_STATUS("Init done");
}

void loop() {
    M5Cardputer.update();
    keys.update();
    // What an open page keeps running, as the web view its server
    Page::serviceOpen(keys.current());
    // A misread is kept on its medium as soon as the screen it happened on is done; nothing is written otherwise
    save_medium_health();
    save_changed_health();
}
