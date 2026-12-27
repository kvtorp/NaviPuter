//
// The web view's answers that the device works out with its own code (info/web-view.md: the page computes nothing the
// device can): the file check, streamed a line of JSON for each file as the check reaches it
//

#include "device_ui.h"
#include <web_server.h>
#include <file_check.h>
#include <logging.h>
#include <records.h>
#include <string.h>
#include <system_store.h>
#include <self_test.h>
#include <cJSON.h>
#include <memory>
#include <new>

// How often a long file's progress is told, so that the browser sees the check alive
static constexpr uint32_t PROGRESS_MS = 2000;

// The reason of the file last reported bad: the error line the check logged for it, the log's own words
static char lastError[LOG_PIECE_LENGTH] = {};
static log_writer_t previousWriter = nullptr;
static uint32_t progressAt = 0;

// Text as the inside of a JSON string: quotes and backslashes escaped, control characters left out
static void json_text(char *out, const size_t size, const char *text) {
    size_t at = 0;

    for (const char *c = text; *c != '\0' && at + 2 < size; c++) {
        const bool escaped = *c == '"' || *c == '\\';
        const bool control = (uint8_t) *c < 0x20;

        if (escaped) {
            out[at++] = '\\';
        }

        if (!control) {
            out[at++] = *c;
        }
    }

    out[at] = '\0';
}

// The log as it goes on, its error lines kept as the reason of the next bad file
static void keep_errors(const char *text, const size_t length) {
    if (length > 2 && text[0] == 'E' && text[1] == 'R') {
        const size_t kept = length < sizeof(lastError) ? length : sizeof(lastError) - 1;
        memcpy(lastError, text, kept);
        lastError[kept] = '\0';
        // The line's own end, not the reason's
        lastError[strcspn(lastError, "\r\n")] = '\0';
    }

    if (previousWriter != nullptr) {
        previousWriter(text, length);
    }
}

static const char *verdict_name(const file_check_t verdict) {
    return verdict == FILE_CHECK_OK ? "sound" : verdict == FILE_CHECK_ABSENT ? "absent" : "bad";
}

static void report_file(const char *label, const char *path, const file_check_t verdict) {
    char name[DATA_PATH_LENGTH + 48];
    char where[DATA_PATH_LENGTH * 2];
    char reason[LOG_PIECE_LENGTH + 32];
    char line[DATA_PATH_LENGTH * 3 + LOG_PIECE_LENGTH * 2];

    json_text(name, sizeof(name), label);
    json_text(where, sizeof(where), path);
    json_text(reason, sizeof(reason), verdict == FILE_CHECK_BAD ? lastError : "");
    snprintf(line, sizeof(line), "{\"label\":\"%s\",\"path\":\"%s\",\"verdict\":\"%s\",\"reason\":\"%s\"}\n", name,
             where, verdict_name(verdict), reason);
    web_reply(line);
    lastError[0] = '\0';
    progressAt = millis();
}

static void report_progress(const char *file, const uint8_t copy, const uint32_t done, const uint32_t total) {
    const uint32_t now = millis();

    if (now - progressAt < PROGRESS_MS) {
        return;
    }

    char name[DATA_PATH_LENGTH];
    char line[DATA_PATH_LENGTH + 96];
    json_text(name, sizeof(name), file);
    // line and lines, not done: done marks the last line
    snprintf(line, sizeof(line), "{\"progress\":\"%s\",\"copy\":%u,\"line\":%lu,\"lines\":%lu}\n", name,
             (unsigned) copy + 1, (unsigned long) done, (unsigned long) total);
    web_reply(line);
    progressAt = now;
}

// A file's check begun: the page marks it as being read
static void report_starting(const char *label, const char *path) {
    char name[DATA_PATH_LENGTH + 48];
    char where[DATA_PATH_LENGTH * 2];
    char line[DATA_PATH_LENGTH * 3 + 64];

    json_text(name, sizeof(name), label);
    json_text(where, sizeof(where), path);
    snprintf(line, sizeof(line), "{\"checking\":\"%s\",\"path\":\"%s\"}\n", name, where);
    web_reply(line);
}

static void show_checking(const bool background) {
    screen.clearScreen();
    screen.println("Checking the");
    screen.println(background ? "background files" : "navigation files");
    screen.println("for the browser");
    screen.update();
}

/*
 * /api/check, ?files=background for the collections, else the navigation's files: the device's own file check, the
 * same as Device > Health > File check, every copy marked as it finds it. One line of JSON for each file, its label,
 * path, verdict and, for a bad one, the error the check logged, after a line as its check begins; a progress line
 * every 2 s within a long file; and a last line with the counts. A repair is the navigator's, on the device
 */
static void send_file_check() {
    char which[16] = {};
    web_argument("files", which, sizeof(which));
    const bool background = strcmp(which, "background") == 0;
    const uint32_t start = millis();

    show_checking(background);
    web_reply_begin("application/x-ndjson");

    lastError[0] = '\0';
    progressAt = start;
    previousWriter = log_writer();
    log_writer() = keep_errors;
    set_file_check_reporter(report_file);
    set_file_check_starting(report_starting);
    set_file_progress(report_progress);

    const file_check_counts_t counts = background ? check_background_files() : check_files();

    set_file_progress(nullptr);
    set_file_check_reporter(nullptr);
    set_file_check_starting(nullptr);
    log_writer() = previousWriter;
    save_changed_health();

    char line[160];
    snprintf(line, sizeof(line),
             "{\"done\":true,\"files\":\"%s\",\"sound\":%d,\"absent\":%d,\"bad\":%d,\"marked\":%s,\"ms\":%lu}\n",
             background ? "background" : "navigation", counts.ok, counts.absent, counts.bad,
             files_marked() ? "true" : "false", (unsigned long) (millis() - start));
    web_reply(line);
    web_reply_end();
    LOG_STATUS("Web: the %s files checked, %d sound, %d absent, %d bad", background ? "background" : "navigation",
               counts.ok, counts.absent, counts.bad);
}

void web_api_routes() {
    web_route("/api/check", send_file_check);
}


// ************** The self test of /api/check

// Counts of the captured lines by their verdicts, and whether every line is a file under the served folders
typedef struct check_lines_t {
    int sound = 0;
    int absent = 0;
    int bad = 0;
    int progress = 0;
    int checking = 0;
    int strange = 0;
    cJSON *done = nullptr;
} check_lines_t;

static void count_line(check_lines_t *lines, cJSON *line) {
    const cJSON *verdict = cJSON_GetObjectItem(line, "verdict");
    const cJSON *path = cJSON_GetObjectItem(line, "path");
    const bool file = cJSON_IsString(verdict) && cJSON_IsString(path) &&
                      (strncmp(path->valuestring, "/sd/navi/", 9) == 0 ||
                       strncmp(path->valuestring, "/flash/navi/", 12) == 0);

    if (cJSON_IsTrue(cJSON_GetObjectItem(line, "done"))) {
        lines->done = line;
        return;
    }

    const bool progress = cJSON_GetObjectItem(line, "progress") != nullptr;
    const bool checking = cJSON_IsString(cJSON_GetObjectItem(line, "checking"));
    lines->progress += progress ? 1 : 0;
    lines->checking += checking ? 1 : 0;
    lines->sound += file && strcmp(verdict->valuestring, "sound") == 0 ? 1 : 0;
    lines->absent += file && strcmp(verdict->valuestring, "absent") == 0 ? 1 : 0;
    lines->bad += file && strcmp(verdict->valuestring, "bad") == 0 ? 1 : 0;
    lines->strange += !file && !progress && !checking ? 1 : 0;
    cJSON_Delete(line);
}

/*
 * The navigation's files checked as the page asks, the answer captured: a line of JSON for each file, under the
 * served folders, as many sound, absent and bad as the last line counts, and that line there
 */
void test_web_file_check(self_test_t *test) {
    static constexpr size_t CHECK_JSON_SIZE = 20000;
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[CHECK_JSON_SIZE]);

    if (!check_true(test, "/api/check: memory for its answer", buffer != nullptr)) {
        return;
    }

    web_capture(buffer.get(), CHECK_JSON_SIZE);
    send_file_check();
    const bool fitted = web_capture_end();
    check_true(test, "/api/check: the answer captured whole", fitted);

    check_lines_t lines;
    const size_t length = strlen(buffer.get());
    char *next = buffer.get();

    while (fitted && *next != '\0') {
        char *end = strchr(next, '\n');

        if (end == nullptr) {
            lines.strange++;
            break;
        }

        *end = '\0';
        cJSON *line = cJSON_Parse(next);
        lines.strange += line == nullptr ? 1 : 0;

        if (line != nullptr) {
            count_line(&lines, line);
        }

        next = end + 1;
    }

    const cJSON *done = lines.done;
    check_true(test, "/api/check: every line JSON, a file under /sd/navi or /flash/navi, or progress",
               lines.strange == 0);
    check_true(test, "/api/check: the last line, the counts of the navigation's files", done != nullptr &&
               strcmp(cJSON_GetObjectItem(done, "files")->valuestring, "navigation") == 0);
    check_true(test, "/api/check: a line for each file the counts give", done != nullptr &&
               cJSON_GetObjectItem(done, "sound")->valueint == lines.sound &&
               cJSON_GetObjectItem(done, "absent")->valueint == lines.absent &&
               cJSON_GetObjectItem(done, "bad")->valueint == lines.bad && lines.sound > 0);
    check_true(test, "/api/check: each file told as its check begins",
               lines.checking == lines.sound + lines.absent + lines.bad);
    test_note(test, "/api/check: %d sound, %d absent, %d bad, %d begun, %d progress lines, %u bytes", lines.sound,
              lines.absent, lines.bad, lines.checking, lines.progress, (unsigned) length);
    cJSON_Delete(lines.done);
}
