#include <Arduino.h>

#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include <M5GFX.h>
#include <FFat.h>
#include <screen.h>
#include <menus.h>
#include <positions.h>

#include <persistence.h>

#include <stars_calc.h>
#include <index.h>

#include "stars_persistence.h"

#define SD_SPI_SCK_PIN 40
#define SD_SPI_MISO_PIN 39
#define SD_SPI_MOSI_PIN 14
#define SD_SPI_CS_PIN 12

M5Canvas canvas(&M5Cardputer.Display);

#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

// Diagnostics for large-file (>2GiB) seek/read/write behavior on this
// arduino-esp32 SD/VFS/FatFs stack. Assumes:
//   - big.bin already exists in the root of the SD card (a real large
//     file, e.g. a drone video), used READ-ONLY here.
//   - the confirmed raw-VFS mount prefix is "/sd" (adjust below if
//     yours differs).
//   - SD.begin(...) has already succeeded before this is called.
//
// Call test_big_file_diagnostics() once, from setup(), after the SD
// card is mounted and (if you're copying big.bin over USB-MSC or
// similar) after the copy has actually finished.

#include <sys/stat.h>

static const char* RAW_PATH  = "/sd/big.bin";
static const char* WRAP_PATH = "/big.bin";          // wrapper paths are root-relative
static const char* SCRATCH_RAW  = "/sd/bigseek_scratch.bin";
static const char* SCRATCH_WRAP = "/bigseek_scratch.bin";

static void print_hex(const uint8_t* buf, size_t n) {
    for (size_t i = 0; i < n; i++) Serial.printf("%02X ", buf[i]);
    Serial.println();
}

void test_big_file_diagnostics() {
    Serial.println("\n=== big_file_diagnostics ===");

    // 0. Self-documenting width check -- confirms or corrects our
    //    assumption about this toolchain rather than relying on it.
    Serial.printf("sizeof(off_t)=%u sizeof(long)=%u sizeof(size_t)=%u sizeof(int32_t)=%u\n",
                  (unsigned)sizeof(off_t), (unsigned)sizeof(long),
                  (unsigned)sizeof(size_t), (unsigned)sizeof(int32_t));

    const uint32_t BOUNDARY = 0x80000000UL; // 2^31 -- the signed/unsigned flip point

    // 1. Wrapper-reported size via File::size().
    File wf = SD.open(WRAP_PATH, FILE_READ);
    uint32_t wrapper_size = 0;
    if (!wf) {
        Serial.println("[wrapper] open(big.bin) failed");
    } else {
        wrapper_size = (uint32_t) wf.size();
        Serial.printf("[wrapper] f.size() = %lu (unsigned) / %ld (same bits, signed)\n",
                      (unsigned long)wrapper_size, (long)(int32_t)wrapper_size);
    }

    // 2. stat() reported size.
    struct stat st;
    if (stat(RAW_PATH, &st) == 0) {
        Serial.printf("[stat]    st_size  = %lu (unsigned) / %ld (signed)\n",
                      (unsigned long)(uint32_t)st.st_size, (long)st.st_size);
    } else {
        Serial.printf("[stat]    failed errno=%d\n", errno);
    }

    // 3. Raw open + lseek(SEEK_END) reported size.
    int fd = open(RAW_PATH, O_RDONLY);
    if (fd < 0) {
        Serial.printf("[raw]     open(big.bin) failed errno=%d\n", errno);
        if (wf) wf.close();
        return;
    }
    off_t end = lseek(fd, 0, SEEK_END);
    Serial.printf("[raw]     lseek(SEEK_END) = %lu (unsigned) / %ld (signed) errno=%d\n",
                  (unsigned long)(uint32_t)end, (long)end, errno);

    // 4. Straddle the exact 2GiB boundary: seek + read at three points,
    //    each built via an explicit unsigned intermediate.
    const int32_t deltas[] = { -4096, 0, 4096 };
    const char* labels[]   = { "2GiB-4096", "2GiB exact", "2GiB+4096" };
    for (int i = 0; i < 3; i++) {
        uint32_t target_u = BOUNDARY + deltas[i];
        off_t target = (off_t)(size_t)target_u;
        off_t r = lseek(fd, target, SEEK_SET);
        Serial.printf("[raw]     [%s] lseek(target=%lu) -> %ld errno=%d\n",
                      labels[i], (unsigned long)target_u, (long)r, errno);
        if (r != (off_t)-1) {
            uint8_t buf[16] = {0};
            ssize_t n = read(fd, buf, sizeof(buf));
            Serial.printf("              read() -> %d bytes: ", (int)n);
            print_hex(buf, sizeof(buf));
        }
    }

    // 5. Cross-check: read the SAME offset (2GiB+65536, well past the
    //    boundary) via wrapper seek() and via raw lseek(), compare bytes.
    uint32_t cross_target = BOUNDARY + 65536;
    uint8_t raw_buf[16] = {0}, wrap_buf[16] = {0};
    bool raw_ok = false, wrap_ok = false;

    off_t rr = lseek(fd, (off_t)(size_t)cross_target, SEEK_SET);
    if (rr != (off_t)-1 && read(fd, raw_buf, sizeof(raw_buf)) == (ssize_t)sizeof(raw_buf)) {
        raw_ok = true;
    }
    Serial.printf("[raw]     seek+read at %lu -> %s\n",
                  (unsigned long)cross_target, raw_ok ? "ok" : "FAILED");

    if (wf) {
        bool seeked = wf.seek(cross_target);
        Serial.printf("[wrapper] seek(%lu) -> %s, position()=%lu\n",
                      (unsigned long)cross_target, seeked ? "ok" : "FAILED",
                      (unsigned long) wf.position());
        if (seeked && wf.read(wrap_buf, sizeof(wrap_buf)) == (int)sizeof(wrap_buf)) {
            wrap_ok = true;
        }
        Serial.printf("[wrapper] read at %lu -> %s\n",
                      (unsigned long)cross_target, wrap_ok ? "ok" : "FAILED");
    }

    if (raw_ok) { Serial.print("   raw    bytes: "); print_hex(raw_buf, sizeof(raw_buf)); }
    if (wrap_ok) { Serial.print("   wrapper bytes: "); print_hex(wrap_buf, sizeof(wrap_buf)); }
    if (raw_ok && wrap_ok) {
        bool match = memcmp(raw_buf, wrap_buf, sizeof(raw_buf)) == 0;
        Serial.printf("   raw vs wrapper at same offset: %s\n", match ? "MATCH" : "MISMATCH");
    }

    close(fd);
    if (wf) wf.close();

    // 6. Write round-trip past 2GiB, on a disposable scratch file
    //    (never touches big.bin). Tests write, not just read/seek.
    Serial.println("--- write round-trip past 2GiB (scratch file) ---");
    int sfd = open(SCRATCH_RAW, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (sfd < 0) {
        Serial.printf("[raw]     create scratch failed errno=%d\n", errno);
    } else {
        uint32_t target_u = BOUNDARY + 65536;
        off_t target = (off_t)(size_t)target_u;
        off_t r = lseek(sfd, target, SEEK_SET);
        Serial.printf("[raw]     seek(%lu) -> %ld errno=%d\n",
                      (unsigned long)target_u, (long)r, errno);
        if (r != (off_t)-1) {
            uint8_t pattern[8] = {0xDE,0xAD,0xBE,0xEF,0xCA,0xFE,0xBA,0xBE};
            ssize_t w = write(sfd, pattern, sizeof(pattern));
            Serial.printf("[raw]     write -> %d bytes errno=%d\n", (int)w, errno);
            fsync(sfd);
        }
        close(sfd);

        // Reopen and verify.
        int vfd = open(SCRATCH_RAW, O_RDONLY);
        if (vfd >= 0) {
            off_t vr = lseek(vfd, target, SEEK_SET);
            uint8_t rbuf[8] = {0};
            ssize_t rn = read(vfd, rbuf, sizeof(rbuf));
            Serial.printf("[raw]     readback after reseek(%lu) -> %d bytes: ",
                          (unsigned long)target_u, (int)rn);
            print_hex(rbuf, sizeof(rbuf));
            close(vfd);
        }

        struct stat st2;
        if (stat(SCRATCH_RAW, &st2) == 0) {
            Serial.printf("[stat]    scratch st_size = %lu (unsigned) / %ld (signed)\n",
                          (unsigned long)(uint32_t)st2.st_size, (long)st2.st_size);
        }

        // Also check the wrapper's own size()/seek() on the same scratch file.
        File swf = SD.open(SCRATCH_WRAP, FILE_READ);
        if (swf) {
            Serial.printf("[wrapper] scratch f.size() = %lu\n", (unsigned long) swf.size());
            swf.close();
        }
    }

    Serial.println("=== end big_file_diagnostics ===\n");
}
// Adjust to whatever mount point your begin() call used.
static const char* TEST_PATH = "/sd/random_access_test.bin";

void test_random_access() {
    // O_CREAT without O_TRUNC: creates if absent, otherwise opens
    // the existing file untouched — the mode you want for a growing
    // index/record file across power cycles.
    int fd = open(TEST_PATH, O_RDWR | O_CREAT | O_TRUNC);
    if (fd < 0) {
        Serial.printf("open failed, errno=%d\n", errno);
        return;
    }

    // Lay down a known 16-byte pattern.
    uint8_t pattern[16];
    for (int i = 0; i < 16; i++) pattern[i] = i;
    lseek(fd, 0, SEEK_SET);
    ssize_t n = write(fd, pattern, sizeof(pattern));
    Serial.printf("initial write: %d bytes\n", (int)n);

    // Seek backward into the middle and overwrite in place —
    // this is the operation that matters: does it land at offset 6,
    // or silently jump to EOF?
    lseek(fd, 6, SEEK_SET);
    uint8_t overwrite[4] = { 0xAA, 0xBB, 0xCC, 0xDD };
    n = write(fd, overwrite, sizeof(overwrite));
    Serial.printf("overwrite: %d bytes at offset 6\n", (int)n);

    fsync(fd);   // force to physical media now, don't wait for close()
    close(fd);

    // Reopen fresh and read back to confirm.
    fd = open(TEST_PATH, O_RDONLY);
    uint8_t readback[16] = {0};
    read(fd, readback, sizeof(readback));
    close(fd);

    Serial.print("readback: ");
    for (int i = 0; i < 16; i++) Serial.printf("%02X ", readback[i]);
    Serial.println();
    // Expect: 00 01 02 03 04 05 AA BB CC DD 0A 0B 0C 0D 0E 0F
    // If you instead see the overwrite bytes tacked on at position 16,
    // something in the mount is forcing append behavior after all.
}

void buildBodyCatalog() {
    int starCatalogue = open(ASTRO_STAR_CATALOGUE, O_RDONLY);

    unsigned long start = micros();
    BodyIndex.openFile(true);
    Serial.println(BodyIndex.getState() == RecordState::Synced ? "BodyIndex opened" : "BodyIndex failed to open");

    StarCatalogueHeader catalogueHeader = StarCatalogueHeader();
    StarCatalogueRecord catalogueRecord = StarCatalogueRecord();

    catalogueHeader.setFileDescriptor(starCatalogue);
    catalogueRecord.setFileDescriptor(starCatalogue);

    if (starCatalogue < 0) {
        Serial.println("No star catalogue");
        return;
    }

    Serial.println("Star catalogue found");

    catalogueHeader.read();

    if (catalogueHeader.getState() != RecordState::Synced) {
        close(starCatalogue);
        Serial.println("Star catalogue header could not be read");
        return;
    }

    if (catalogueHeader.getFileType() != FILE_TYPE_STAR_CATALOGUE) {
        close(starCatalogue);
        Serial.println("Star catalogue file is not a star catalogue");
        return;
    }

    int numberOfStars = catalogueHeader.getNumStars();

    for (int i = 0; i < numberOfStars; i++) {
        catalogueRecord.reset();
        catalogueRecord.readNext();
        if (catalogueRecord.getState() != RecordState::Synced) {
            Serial.print("Star catalogue record could not be read: ");
            Serial.println(i);
            continue;
        }

        BodyIndex.add(catalogueRecord.getStarName(), STAR(catalogueRecord.getStarIndex()));
    }

    int solarCatalogue = open(ASTRO_SOLAR_SYSTEM_CATALOGUE, O_RDONLY);

    if (solarCatalogue < 0) {
        Serial.println("No solar system catalogue");
        return;
    }

    SolarCatalogHeader solarHeader = SolarCatalogHeader();
    SolarCatalogBody solarBody = SolarCatalogBody();

    solarHeader.setFileDescriptor(solarCatalogue);
    solarBody.setFileDescriptor(solarCatalogue);

    Serial.println("Solar catalogue found");

    solarHeader.read();

    if (solarHeader.getState() != RecordState::Synced) {
        close(solarCatalogue);
        Serial.println("Solar catalogue header could not be read");
        return;
    }

    if (solarHeader.getFileType() != FILE_TYPE_SOLAR_CATALOGUE) {
        close(solarCatalogue);
        Serial.println("Solar catalogue file is not a solar catalogue");
        return;
    }

    int numberOfBodies = solarHeader.getNumObjects();

    for (int i = 0; i < numberOfBodies; i++) {
        solarBody.reset();
        solarBody.readNext();

        if (solarBody.getState() != RecordState::Synced) {
            Serial.print("Solar catalogue record could not be read: ");
            Serial.println(i);
            continue;
        }

        if (solarBody.getUsed() == 0) {
            Serial.print("Skipping ");
            Serial.println(solarBody.getName().buffer);
            continue;
        }

        Serial.print("Adding ");
        Serial.println(solarBody.getName().buffer);
        BodyIndex.add(solarBody.getName(), SOLAR(solarBody.getBodyIndex()));
    }

    BodyIndex.closeFile();

    unsigned long end = micros();

    Serial.println("Runtime");
    Serial.println(end - start);

    file_string name = { };

    name = { };
    memcpy(name.buffer, "s", 1);
    index_result_t lr = BodyIndex.lookup(name);

    Serial.println("Result of lookup of s");
    Serial.println(lr.count);
    for (int i = 0; i < lr.count; i++) {
        if (IS_STAR(lr.results[i])) {
            catalogueRecord.reset();
            catalogueRecord.readAt(STAR_INDEX(lr.results[i]));
            Serial.println(catalogueRecord.getStarName().buffer);
        } else {
            solarBody.reset();
            solarBody.readAt(lr.results[i]);
            Serial.println(solarBody.getName().buffer);
        }
    }

    name = { };
    memcpy(name.buffer, "ve", 2);
    lr = BodyIndex.lookup(name);

    Serial.println("Result of lookup of ve");
    Serial.println(lr.count);
    for (int i = 0; i < lr.count; i++) {
        if (IS_STAR(lr.results[i])) {
            catalogueRecord.reset();
            catalogueRecord.readAt(STAR_INDEX(lr.results[i]));
            Serial.println(catalogueRecord.getStarName().buffer);
        } else {
            solarBody.reset();
            solarBody.readAt(lr.results[i]);
            Serial.println(solarBody.getName().buffer);
        }
    }

    name = { };
    memcpy(name.buffer, "v", 2);
    lr = BodyIndex.lookup(name);

    Serial.println("Result of lookup of v");
    Serial.println(lr.count);
    for (int i = 0; i < lr.count; i++) {
        if (IS_STAR(lr.results[i])) {
            catalogueRecord.reset();
            catalogueRecord.readAt(STAR_INDEX(lr.results[i]));
            Serial.println(catalogueRecord.getStarName().buffer);
        } else {
            solarBody.reset();
            solarBody.readAt(lr.results[i]);
            Serial.println(solarBody.getName().buffer);
        }
    }

    name = { };
    memcpy(name.buffer, "de", 2);
    lr = BodyIndex.lookup(name);

    Serial.println("Result of lookup of de");
    Serial.println(lr.count);
    for (int i = 0; i < lr.count; i++) {
        if (IS_STAR(lr.results[i])) {
            catalogueRecord.reset();
            catalogueRecord.readAt(STAR_INDEX(lr.results[i]));
            Serial.println(catalogueRecord.getStarName().buffer);
        } else {
            solarBody.reset();
            solarBody.readAt(lr.results[i]);
            Serial.println(solarBody.getName().buffer);
        }
    }

    name = { };
    memcpy(name.buffer, "a", 1);
    lr = BodyIndex.lookup(name);

    Serial.println("Result of lookup of a");
    Serial.println(lr.count);
    for (int i = 0; i < lr.count; i++) {
        if (IS_STAR(lr.results[i])) {
            catalogueRecord.reset();
            catalogueRecord.readAt(STAR_INDEX(lr.results[i]));
            Serial.println(catalogueRecord.getStarName().buffer);
        } else {
            solarBody.reset();
            solarBody.readAt(lr.results[i]);
            Serial.println(solarBody.getName().buffer);
        }
    }

    name = { };
    memcpy(name.buffer, "ac", 2);
    lr = BodyIndex.lookup(name);

    Serial.println("Result of lookup of ac");
    Serial.println(lr.count);
    for (int i = 0; i < lr.count; i++) {
        if (IS_STAR(lr.results[i])) {
            catalogueRecord.reset();
            catalogueRecord.readAt(STAR_INDEX(lr.results[i]));
            Serial.println(catalogueRecord.getStarName().buffer);
        } else {
            solarBody.reset();
            solarBody.readAt(lr.results[i]);
            Serial.println(solarBody.getName().buffer);
        }
    }

}

void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);

    WiFi.mode(WIFI_OFF);

    Serial.begin(115200);

    SPI.begin(SD_SPI_SCK_PIN, SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_CS_PIN);
    delay(3000);
    if (!SD.begin(SD_SPI_CS_PIN, SPI, 25000000, "/sd", 20, true)) {
        Serial.println("Card failed, or not present");
    }
    else {/*
        delay(10000);
        Serial.println("Card mounted");
        Serial.println("Testing big file seek");
        test_big_file_diagnostics();
        Serial.println("Testing random access");
        test_random_access();
 */
    }
    Serial.println("Starting init");
    setup_persistence();
    load_now();
    Positions.load();
    BodyIndex.initialise();
    if (BodyIndex.isEmpty()) {
        Serial.println("Body index is empty, trying to regenerate");
        buildBodyCatalog();
        BodyIndex.initialise();
    }
    screen.init(&canvas);
    KeyboardListener* root = getRootMenu();
    keys.setRootListener(root);
    root->display();
    Serial.println("Init done");
}

void loop() {
    M5Cardputer.update();
    keys.update();
}
