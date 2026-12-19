#include "serial_files.h"
#include <logging.h>
#include <records.h>
#include <mbedtls/base64.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <memory>
#include <new>

#if NAVIPUTER_SERIAL_KEYS && defined(NAVIPUTER_RELEASE)
#error "Serial files are for debug builds only: remove NAVIPUTER_SERIAL_KEYS from build_flags for a release"
#endif

static constexpr uint32_t LINE_TIMEOUT_MS = 10000;
/*
 * Bytes in a line of base64, 172 characters: a whole line and its number fit the USB serial's 256 bytes each way.
 * Larger buffers kept for good would take heap a release does not lose, and the self test measures the heap the
 * indexes are built in: a debug build keeps a release's memory (2026-12-17, 2 KB each way cost the body index its
 * build in memory). A put enlarges the receive buffer while it runs, for its window
 */
static constexpr size_t CHUNK = 128;
static constexpr size_t LINE_LENGTH = 256;          // A command, or a line of base64, with room to spare
static constexpr size_t PATH_LENGTH = 128;

// zlib's CRC-32, as Python's zlib.crc32 gives it, carried on from crc
static uint32_t crc32_update(uint32_t crc, const uint8_t *data, const size_t length) {
    crc = ~crc;

    for (size_t n = 0; n < length; n++) {
        crc ^= data[n];

        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }

    return ~crc;
}

typedef enum {
    LINE_READ,
    LINE_GARBLED,       // Longer than a line can be: two run together, their ending lost
    LINE_TIMEOUT
} line_read_t;

// A line from Serial, without its line ending. One too long is read to its end and given as garbled
static line_read_t read_line(char *line, const size_t size) {
    size_t length = 0;
    bool overflowed = false;
    uint32_t last = millis();

    // Each byte read as it comes, other tasks let run while none has: a millisecond's sleep for each would slow a put
    while (millis() - last < LINE_TIMEOUT_MS) {
        const int c = Serial.read();

        if (c < 0) {
            yield();
            continue;
        }

        last = millis();

        if (c == '\r') {
            continue;
        }

        if (c == '\n') {
            line[length] = '\0';
            return overflowed ? LINE_GARBLED : LINE_READ;
        }

        overflowed = overflowed || length + 1 >= size;
        length = overflowed ? 0 : length;

        if (!overflowed) {
            line[length++] = (char) c;
        }
    }

    return LINE_TIMEOUT;
}

// The PC's answer to a line sent: 'A' it has it, 'R' send it again; 0 if none came in time
static char wait_for_answer() {
    const uint32_t start = millis();

    while (Serial.available() <= 0) {
        if (millis() - start >= LINE_TIMEOUT_MS) {
            return 0;
        }

        delay(1);
    }

    return (char) Serial.read();
}

/*
 * A line to the PC, numbered, sent again for as long as the PC asks: the USB serial loses a whole line now and then,
 * even with room for it, and the PC asks again when one is late. The number lets the PC drop a line it already has,
 * when the late one comes after all. False if the PC stopped answering
 */
static bool send_line(const uint32_t number, const char *line) {
    char answer = 'R';

    for (int tries = 0; answer == 'R' && tries < 10; tries++) {
        Serial.printf("%lu %s\n", (unsigned long) number, line);
        answer = wait_for_answer();
    }

    return answer == 'A';
}

static void answer_error(const char *what) {
    Serial.printf("FILE ERROR %s\n", what);
}

// The folder of a path, made if it is not there; nothing for a file at the top
static void make_folder(const char *path) {
    char folder[PATH_LENGTH] = {};
    strncpy(folder, path, sizeof(folder) - 1);
    char *slash = strrchr(folder, '/');

    if (slash == nullptr || slash == folder) {
        return;
    }

    *slash = '\0';
    mkdir(folder, 0775);
}

// Lines asked for again in a row before a put is given up
static constexpr int MOST_AGAIN = 20;

/*
 * A put's window: the PC sends this many lines ahead of the acknowledgements, so that it need not wait for each. The
 * USB serial drops what comes when its receive buffer is full, so the window fits the buffer, which is enlarged for
 * the put and given back after it: a debug build keeps a release's heap between commands (2026-12-17)
 */
static constexpr size_t PUT_WINDOW = 16;
static constexpr size_t PUT_LINE_MOST = 184;        // "<n> ", 172 characters of base64, the line ending
static constexpr size_t PUT_RX_BUFFER = 4096;       // The window's lines, and room for the device's slowest writes
static constexpr size_t USUAL_RX_BUFFER = 256;      // The USB serial's own
static constexpr size_t PUT_WRITE_BUFFER = 4096;    // Bytes collected before a write to the card, a cluster at once
static constexpr uint32_t AGAIN_PAUSE_MS = 300;     // A line asked for again no sooner than this after the last ask

static_assert(PUT_WINDOW * PUT_LINE_MOST <= PUT_RX_BUFFER, "the window must fit the receive buffer");

/*
 * What is still coming read and dropped, until nothing has come for QUIET_MS, at most QUIET_MOST_MS: after a put,
 * lines of the window sent after an error, before the receive buffer is replaced, which the USB serial's interrupt
 * must not be writing into
 */
static constexpr uint32_t QUIET_MS = 200;
static constexpr uint32_t QUIET_MOST_MS = 3000;

static void wait_for_quiet() {
    const uint32_t start = millis();
    uint32_t last = start;

    while (millis() - last < QUIET_MS && millis() - start < QUIET_MOST_MS) {
        if (Serial.available() > 0) {
            Serial.read();
            last = millis();
            continue;
        }

        delay(1);
    }
}

// The bytes collected written to the open file, and the count reset. False if the write failed
static uint32_t writingMs = 0;     // The time a put has spent writing to the card, for its status line
static uint32_t readingMs = 0;     // And waiting for and reading its lines

static bool write_pending(const int fd, const uint8_t *pending, size_t *count) {
    const uint32_t start = millis();
    const ssize_t written = *count == 0 ? 0 : write(fd, pending, *count);
    const bool whole = written == (ssize_t) *count;
    *count = 0;
    writingMs += millis() - start;
    return whole;
}

/*
 * The numbered lines of base64, "<n> <base64>", into the open file, each answered "FILE ACK <bytes so far>". The PC
 * sends a window of lines ahead. The USB serial loses bytes now and then: a line garbled, or of a later number than
 * the next, is asked for again, "FILE AGAIN <n>", after which the PC sends again from there; asked once until the PC
 * has had time to answer, as the lines of the window already sent come after. One already had is passed over. True if
 * size bytes came, with the CRC
 */
static bool wrapReceive(const int fd, uint8_t *pending, const uint32_t size, const uint32_t crc) {
    char line[LINE_LENGTH] = {};
    uint8_t chunk[CHUNK + 4] = {};
    size_t pendingCount = 0;
    uint32_t received = 0;
    uint32_t running = 0;
    uint32_t expected = 0;
    uint32_t askedAt = 0;
    bool asked = false;
    int again = 0;

    writingMs = 0;
    readingMs = 0;

    while (received < size) {
        const uint32_t reading = millis();
        const line_read_t got = read_line(line, sizeof(line));
        readingMs += millis() - reading;

        if (got == LINE_TIMEOUT) {
            LOG_ERROR("ER1701", "Serial files: no line after %lu of %lu bytes", (unsigned long) received,
                      (unsigned long) size);
            answer_error("timeout");
            return false;
        }

        unsigned long number = 0;
        int start = 0;
        const bool numbered = got == LINE_READ && sscanf(line, "%lu %n", &number, &start) == 1 && start > 0;

        if (numbered && number < expected) {
            continue;
        }

        size_t decoded = 0;
        const int status = numbered && number == expected
            ? mbedtls_base64_decode(chunk, sizeof(chunk), &decoded, (const unsigned char *) line + start,
                                    strlen(line + start))
            : -1;
        const bool sound = status == 0 && decoded > 0 && received + decoded <= size;

        if (!sound && asked && millis() - askedAt < AGAIN_PAUSE_MS) {
            continue;
        }

        if (!sound && ++again > MOST_AGAIN) {
            LOG_ERROR("ER1702", "Serial files: line %lu asked for %d times, at %lu bytes", (unsigned long) expected,
                      MOST_AGAIN, (unsigned long) received);
            answer_error("base64");
            return false;
        }

        if (!sound) {
            Serial.printf("FILE AGAIN %lu\n", (unsigned long) expected);
            asked = true;
            askedAt = millis();
            continue;
        }

        again = 0;
        asked = false;

        if (pendingCount + decoded > PUT_WRITE_BUFFER && !write_pending(fd, pending, &pendingCount)) {
            LOG_ERROR("ER1703", "Serial files: write failed at %lu bytes", (unsigned long) received);
            answer_error("write");
            return false;
        }

        memcpy(pending + pendingCount, chunk, decoded);
        pendingCount += decoded;
        running = crc32_update(running, chunk, decoded);
        received += decoded;
        expected++;
        Serial.printf("FILE ACK %lu\n", (unsigned long) received);
    }

    if (!write_pending(fd, pending, &pendingCount)) {
        LOG_ERROR("ER1715", "Serial files: the last write failed, at %lu bytes", (unsigned long) received);
        answer_error("write");
        return false;
    }

    if (running != crc) {
        LOG_ERROR("ER1704", "Serial files: CRC %08lx, expected %08lx", (unsigned long) running, (unsigned long) crc);
        answer_error("crc");
        return false;
    }

    return true;
}

/*
 * The file put into <path>.part, then renamed. The receive buffer enlarged and the write buffer taken from the heap
 * for the put, both given back after it, with the PC quiet: it sends nothing between its last line and the answer
 */
static void put(const char *path, const uint32_t size, const uint32_t crc) {
    char part[PATH_LENGTH + 8] = {};
    snprintf(part, sizeof(part), "%s.part", path);
    make_folder(path);
    remove(part);

    std::unique_ptr<uint8_t[]> pending(new (std::nothrow) uint8_t[PUT_WRITE_BUFFER]);

    if (!pending) {
        LOG_ERROR("ER1716", "Serial files: no memory for a write buffer of %u bytes", (unsigned) PUT_WRITE_BUFFER);
        answer_error("memory");
        return;
    }

    const int fd = open(part, O_RDWR | O_CREAT | O_EXCL, 0644);

    if (fd < 0) {
        LOG_ERROR("ER1705", "Serial files: %s could not be made", part);
        answer_error("open");
        return;
    }

    // Without the larger buffer, a window of one line, as before windows
    const bool enlarged = Serial.setRxBufferSize(PUT_RX_BUFFER) == PUT_RX_BUFFER;

    if (!enlarged) {
        LOG_ERROR("ER1717", "Serial files: no memory for a receive buffer of %u bytes", (unsigned) PUT_RX_BUFFER);
        Serial.setRxBufferSize(USUAL_RX_BUFFER);
    }

    Serial.printf("FILE READY %u\n", (unsigned) (enlarged ? PUT_WINDOW : 1));
    const bool received = wrapReceive(fd, pending.get(), size, crc);
    close(fd);
    pending.reset();
    wait_for_quiet();
    Serial.setRxBufferSize(USUAL_RX_BUFFER);

    if (!received) {
        remove(part);
        return;
    }

    remove(path);

    if (rename(part, path) != 0) {
        LOG_ERROR("ER1706", "Serial files: %s could not be renamed", part);
        remove(part);
        answer_error("rename");
        return;
    }

    LOG_STATUS("Serial files: %s put, %lu bytes, %lu ms reading lines, %lu ms writing", path, (unsigned long) size,
               (unsigned long) readingMs, (unsigned long) writingMs);
    Serial.printf("FILE OK %s %lu\n", path, (unsigned long) size);
}

static void wrapSend(const int fd, const uint32_t size) {
    uint8_t chunk[CHUNK] = {};
    unsigned char line[LINE_LENGTH] = {};
    uint32_t running = 0;
    uint32_t sent = 0;
    uint32_t number = 0;

    Serial.printf("FILE BEGIN %lu\n", (unsigned long) size);

    while (sent < size) {
        const ssize_t got = read(fd, chunk, sizeof(chunk));

        if (got <= 0) {
            LOG_ERROR("ER1707", "Serial files: read failed at %lu bytes", (unsigned long) sent);
            answer_error("read");
            return;
        }

        size_t encoded = 0;
        mbedtls_base64_encode(line, sizeof(line), &encoded, chunk, (size_t) got);
        line[encoded] = '\0';
        running = crc32_update(running, chunk, (size_t) got);
        sent += (uint32_t) got;

        // The next line only once the PC has this one, this one again if it asks
        if (!send_line(number++, (const char *) line)) {
            LOG_ERROR("ER1713", "Serial files: no acknowledgement after %lu bytes", (unsigned long) sent);
            answer_error("timeout");
            return;
        }
    }

    Serial.printf("FILE END %08lx\n", (unsigned long) running);
    LOG_STATUS("Serial files: %lu bytes sent", (unsigned long) size);
}

static void get(const char *path) {
    const int fd = open(path, O_RDONLY);

    if (fd < 0) {
        LOG_ERROR("ER1708", "Serial files: %s could not be opened", path);
        answer_error("open");
        return;
    }

    struct stat status = {};
    const bool known = fstat(fd, &status) == 0;

    if (!known) {
        LOG_ERROR("ER1712", "Serial files: the size of %s could not be had", path);
        answer_error("stat");
        close(fd);
        return;
    }

    wrapSend(fd, (uint32_t) status.st_size);
    close(fd);
}

static void list(const char *folder) {
    DIR *dir = opendir(folder);

    if (dir == nullptr) {
        LOG_ERROR("ER1709", "Serial files: no folder %s", folder);
        answer_error("folder");
        return;
    }

    char path[PATH_LENGTH * 2] = {};
    const struct dirent *entry = nullptr;

    while ((entry = readdir(dir)) != nullptr) {
        struct stat status = {};
        snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name);
        const bool known = stat(path, &status) == 0;
        const long size = !known || S_ISDIR(status.st_mode) ? -1 : (long) status.st_size;
        Serial.printf("FILE ENTRY %s %ld\n", entry->d_name, size);
    }

    closedir(dir);
    Serial.println("FILE END");
}

// The USB serial waits this long for room before it drops what is written: longer while a file goes out, as the PC may
// be slow to read; the usual 100 ms after, so that logging never waits long without a PC
static constexpr uint32_t FILE_TX_TIMEOUT_MS = 2000;
static constexpr uint32_t USUAL_TX_TIMEOUT_MS = 100;

// What SAY shows, set by the device's start; nothing without it
static void (*sayHandler)(const char *text, bool sound) = nullptr;

void serial_files_on_say(void (*say)(const char *text, bool sound)) {
    sayHandler = say;
}

// SAY and CALL, CALL with sound
static void say(const char *line, const bool sound) {
    const char *text = line + (sound ? 4 : 3);

    while (*text == ' ') {
        text++;
    }

    if (sayHandler == nullptr) {
        LOG_ERROR("ER1718", "Serial files: nothing to show SAY with");
        answer_error("say");
        return;
    }

    LOG_STATUS("Serial files: said \"%s\"%s", text, sound ? ", with sound" : "");
    sayHandler(text, sound);
    Serial.println("FILE OK said");
}

static void wrapCommand() {
    char line[LINE_LENGTH] = {};
    char verb[8] = {};
    char path[PATH_LENGTH] = {};
    unsigned long size = 0;
    unsigned long crc = 0;

    if (read_line(line, sizeof(line)) != LINE_READ) {
        LOG_ERROR("ER1710", "Serial files: no command line");
        answer_error("command");
        return;
    }

    const int fields = sscanf(line, "%7s %127s %lu %lx", verb, path, &size, &crc);

    if (strcmp(verb, "SAY") == 0 || strcmp(verb, "CALL") == 0) {
        say(line, strcmp(verb, "CALL") == 0);
        return;
    }

    if (strcmp(verb, "PUT") == 0 && fields == 4) {
        put(path, (uint32_t) size, (uint32_t) crc);
        return;
    }

    if (strcmp(verb, "GET") == 0 && fields >= 2) {
        get(path);
        return;
    }

    if (strcmp(verb, "LS") == 0 && fields >= 2) {
        list(path);
        return;
    }

    if (strcmp(verb, "RM") == 0 && fields >= 2) {
        const bool removed = remove(path) == 0;

        if (!removed) {
            LOG_ERROR("ER1714", "Serial files: %s could not be removed", path);
            answer_error("remove");
            return;
        }

        LOG_STATUS("Serial files: %s removed", path);
        Serial.printf("FILE OK %s removed\n", path);
        return;
    }

    LOG_ERROR("ER1711", "Serial files: no such command: %s", line);
    answer_error("command");
}

void serial_file_command() {
    Serial.setTxTimeoutMs(FILE_TX_TIMEOUT_MS);
    wrapCommand();
    Serial.setTxTimeoutMs(USUAL_TX_TIMEOUT_MS);
}
