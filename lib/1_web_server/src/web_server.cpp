#include "web_server.h"
#include "web_page.h"
#include <logging.h>
#include <WiFi.h>
#include <WebServer.h>
#include <uri/UriGlob.h>
#include <esp_mac.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <memory>
#include <new>

// Made at the start and given back at the stop, so that the server costs no heap while WiFi is off
static std::unique_ptr<WebServer> server;
static uint32_t requests = 0;
static uint64_t bytesSent = 0;

// The folders a file may be served from: the data, never anything else on the card or in the flash
static const char *const SERVED_FOLDERS[] = { "/sd/navi", "/flash/navi" };
static constexpr size_t SERVED_FOLDER_COUNT = sizeof(SERVED_FOLDERS) / sizeof(SERVED_FOLDERS[0]);

// The longest path served, and how deep the listing goes: /sd/navi/1/solar.bin, /sd/navi/test/...
static constexpr size_t WEB_PATH_LENGTH = 96;
static constexpr int LIST_DEPTH = 3;

// A file goes out in pieces of this size, from the heap while it is sent
static constexpr size_t SEND_PIECE = 4096;

static constexpr uint8_t ACCESS_POINT_CHANNEL = 1;
static constexpr uint8_t MOST_STATIONS = 4;

// The web view's boot: "NVWB" in memory that a software restart leaves as it was, and power on fills at random
static constexpr uint32_t WEB_BOOT_MARK = 0x4E565742;
RTC_NOINIT_ATTR static uint32_t webBootMark;

void web_network_name(char *text, const size_t size) {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(text, size, "NaviPuter-%02X%02X", mac[4], mac[5]);
}

void web_address(char *text, const size_t size) {
    snprintf(text, size, "http://%s/", WiFi.softAPIP().toString().c_str());
}

void web_boot_mark() {
    webBootMark = WEB_BOOT_MARK;
}

bool web_boot_marked() {
    static int marked = -1;

    if (marked < 0) {
        marked = esp_reset_reason() == ESP_RST_SW && webBootMark == WEB_BOOT_MARK ? 1 : 0;
        webBootMark = 0;
    }

    return marked == 1;
}

bool web_running() {
    return server != nullptr;
}

uint8_t web_stations() {
    return server == nullptr ? 0 : WiFi.softAPgetStationNum();
}

uint32_t web_requests() {
    return requests;
}

uint64_t web_bytes_sent() {
    return bytesSent;
}


// ************** The page

static void send_page() {
    requests++;
    server->sendHeader("Content-Encoding", "gzip");
    server->sendHeader("Cache-Control", "no-cache");
    server->send_P(200, "text/html", (const char *) WEB_PAGE, WEB_PAGE_LENGTH);
    LOG_STATUS("Web: the page, %u bytes gzipped", (unsigned) WEB_PAGE_LENGTH);
}


// ************** The list of files

// The JSON of one entry, ",{...}" after the first
static void send_entry(const char *path, const long size, bool *first) {
    char line[WEB_PATH_LENGTH + 48];
    snprintf(line, sizeof(line), "%s{\"path\":\"%s\",\"size\":%ld}", *first ? "" : ",", path, size);
    *first = false;
    server->sendContent(line);
}

// The files of a folder and of its folders, depth levels down; names that would need escaping in JSON are left out
static void send_folder(const char *folder, const int depth, bool *first) {
    DIR *dir = opendir(folder);

    if (dir == nullptr) {
        return;
    }

    char path[WEB_PATH_LENGTH] = {};
    const struct dirent *entry = nullptr;

    while ((entry = readdir(dir)) != nullptr) {
        const bool plain = strpbrk(entry->d_name, "\"\\") == nullptr && entry->d_name[0] != '.';
        const int written = snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name);

        if (!plain || written < 0 || (size_t) written >= sizeof(path)) {
            continue;
        }

        struct stat status = {};
        const bool known = stat(path, &status) == 0;

        if (known && S_ISDIR(status.st_mode)) {
            if (depth > 1) {
                send_folder(path, depth - 1, first);
            }
            continue;
        }

        send_entry(path, known ? (long) status.st_size : -1, first);
    }

    closedir(dir);
}

static void send_file_list() {
    requests++;
    bool first = true;

    server->setContentLength(CONTENT_LENGTH_UNKNOWN);
    server->send(200, "application/json", "");
    server->sendContent("{\"files\":[");

    for (size_t n = 0; n < SERVED_FOLDER_COUNT; n++) {
        send_folder(SERVED_FOLDERS[n], LIST_DEPTH, &first);
    }

    server->sendContent("]}");
    server->sendContent("");
    LOG_STATUS("Web: the list of files");
}


// ************** A file

// Under a served folder, and never out of it
static bool servable(const char *path) {
    if (strstr(path, "..") != nullptr || strlen(path) >= WEB_PATH_LENGTH) {
        return false;
    }

    for (size_t n = 0; n < SERVED_FOLDER_COUNT; n++) {
        const size_t length = strlen(SERVED_FOLDERS[n]);

        if (strncmp(path, SERVED_FOLDERS[n], length) == 0 && path[length] == '/') {
            return true;
        }
    }

    return false;
}

/*
 * The file from its descriptor, size bytes, in pieces. A read that fails cuts the answer short, so that the page sees
 * fewer bytes than were promised, and trusts none of it. A piece the browser does not take whole ends it too: a
 * browser gone, or no longer reading, would otherwise hold the device for the write's timeout at every piece, hours
 * for a large file (2026-12-26)
 */
static void wrapSendFile(const int fd, const char *path, const size_t size) {
    std::unique_ptr<uint8_t[]> piece(new (std::nothrow) uint8_t[SEND_PIECE]);

    if (piece == nullptr) {
        LOG_ERROR("ER2001", "Web: no memory to send %s", path);
        server->send(503, "text/plain", "No memory");
        return;
    }

    server->setContentLength(size);
    server->send(200, "application/octet-stream", "");
    WiFiClient client = server->client();
    size_t sent = 0;

    while (sent < size) {
        const ssize_t got = read(fd, piece.get(), SEND_PIECE);

        if (got <= 0) {
            LOG_ERROR("ER2002", "Web: %s could not be read at %u of %u bytes", path, (unsigned) sent, (unsigned) size);
            client.stop();
            return;
        }

        const size_t written = client.write(piece.get(), (size_t) got);
        sent += written;
        bytesSent += (uint64_t) written;

        if (written < (size_t) got) {
            LOG_ERROR("ER2008", "Web: %s not taken by the browser at %u of %u bytes", path, (unsigned) sent,
                      (unsigned) size);
            client.stop();
            return;
        }
    }

    LOG_STATUS("Web: %s, %u bytes", path, (unsigned) size);
}

static void send_file(const char *path) {
    requests++;

    if (!servable(path)) {
        LOG_ERROR("ER2003", "Web: %s is not served", path);
        server->send(403, "text/plain", "Not served");
        return;
    }

    const int fd = open(path, O_RDONLY);

    if (fd < 0) {
        server->send(404, "text/plain", "No such file");
        return;
    }

    struct stat status = {};
    const bool known = fstat(fd, &status) == 0;

    if (!known) {
        LOG_ERROR("ER2004", "Web: the size of %s could not be had", path);
        server->send(500, "text/plain", "No size");
        close(fd);
        return;
    }

    wrapSendFile(fd, path, (size_t) status.st_size);
    close(fd);
}

// A file under /files: its path on the device after that
static void send_file_asked() {
    const String uri = server->uri();
    send_file(uri.c_str() + strlen("/files"));
}

// Every path the routes do not take
static void send_other() {
    requests++;
    server->send(404, "text/plain", "Not found");
}


// ************** The card's copy

static const char *const CARD_PAGE = "/sd/navi/naviview.html";
static const char *const CARD_PAGE_NEW = "/sd/navi/naviview.new";

// True when the open file holds the page as it is, byte for byte
static bool wrapSameAsPage(const int fd, uint8_t *piece) {
    size_t compared = 0;

    while (compared < WEB_PAGE_HTML_LENGTH) {
        const size_t wanted = std::min(SEND_PIECE, WEB_PAGE_HTML_LENGTH - compared);
        const ssize_t got = read(fd, piece, wanted);

        if (got != (ssize_t) wanted || memcmp(piece, WEB_PAGE_HTML + compared, wanted) != 0) {
            return false;
        }

        compared += wanted;
    }

    return true;
}

static bool card_page_current(uint8_t *piece) {
    struct stat status = {};

    if (stat(CARD_PAGE, &status) != 0 || (size_t) status.st_size != WEB_PAGE_HTML_LENGTH) {
        return false;
    }

    const int fd = open(CARD_PAGE, O_RDONLY);

    if (fd < 0) {
        return false;
    }

    const bool same = wrapSameAsPage(fd, piece);
    close(fd);
    return same;
}

// The page written whole into the open file
static bool wrapWritePage(const int fd) {
    size_t written = 0;

    while (written < WEB_PAGE_HTML_LENGTH) {
        const size_t wanted = std::min(SEND_PIECE, WEB_PAGE_HTML_LENGTH - written);
        const ssize_t put = write(fd, WEB_PAGE_HTML + written, wanted);

        if (put != (ssize_t) wanted) {
            return false;
        }

        written += wanted;
    }

    return true;
}

bool web_page_to_card() {
    std::unique_ptr<uint8_t[]> piece(new (std::nothrow) uint8_t[SEND_PIECE]);

    if (piece == nullptr) {
        LOG_ERROR("ER2009", "Web: no memory to compare the card's copy of the page");
        return false;
    }

    if (card_page_current(piece.get())) {
        return true;
    }

    const int fd = open(CARD_PAGE_NEW, O_WRONLY | O_CREAT | O_TRUNC, 0644);

    if (fd < 0) {
        LOG_ERROR("ER2010", "Web: %s could not be made", CARD_PAGE_NEW);
        return false;
    }

    const bool written = wrapWritePage(fd);
    const bool closed = close(fd) == 0;

    if (!written || !closed) {
        LOG_ERROR("ER2011", "Web: the page could not be written to %s", CARD_PAGE_NEW);
        unlink(CARD_PAGE_NEW);
        return false;
    }

    // FAT renames onto no file: the old copy goes first, the new one taking its place
    unlink(CARD_PAGE);
    const bool renamed = rename(CARD_PAGE_NEW, CARD_PAGE) == 0;

    if (!renamed) {
        LOG_ERROR("ER2012", "Web: %s could not be renamed to %s", CARD_PAGE_NEW, CARD_PAGE);
        return false;
    }

    LOG_STATUS("Web: the page's copy written to %s, %u bytes", CARD_PAGE, (unsigned) WEB_PAGE_HTML_LENGTH);
    return true;
}


// ************** On and off

bool web_start(const char *password) {
    if (server != nullptr) {
        return true;
    }

    char name[WEB_NAME_LENGTH];
    web_network_name(name, sizeof(name));
    const uint32_t heapBefore = ESP.getFreeHeap();

    WiFi.mode(WIFI_AP);
    const bool access = WiFi.softAP(name, password, ACCESS_POINT_CHANNEL, 0, MOST_STATIONS);

    if (!access) {
        LOG_ERROR("ER2005", "Web: the access point %s could not be started", name);
        WiFi.mode(WIFI_OFF);
        return false;
    }

    server.reset(new (std::nothrow) WebServer(80));

    if (server == nullptr) {
        LOG_ERROR("ER2006", "Web: no memory for the server");
        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_OFF);
        return false;
    }

    requests = 0;
    bytesSent = 0;

    server->on("/", HTTP_GET, send_page);
    server->on("/api/files", HTTP_GET, send_file_list);
    server->on(UriGlob("/files/*"), HTTP_GET, send_file_asked);
    server->onNotFound(send_other);
    server->begin();

    LOG_STATUS("Web: on, %s at %s; heap free %u bytes, %u before, largest block %u", name,
               WiFi.softAPIP().toString().c_str(), (unsigned) ESP.getFreeHeap(), (unsigned) heapBefore,
               (unsigned) ESP.getMaxAllocHeap());
    return true;
}

void web_stop() {
    if (server == nullptr) {
        return;
    }

    server->stop();
    server.reset();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    LOG_STATUS("Web: off, %lu requests, %llu bytes of files sent; heap free %u bytes", (unsigned long) requests,
               (unsigned long long) bytesSent, (unsigned) ESP.getFreeHeap());
}

void web_service() {
    if (server == nullptr) {
        return;
    }

    server->handleClient();
}
