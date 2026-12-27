#include "web_server.h"
#include "web_page.h"
#include "web_licences.h"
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
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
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

// How long the home network is given to take the device before the access point is started instead
static constexpr uint32_t STATION_WAIT_MS = 12000;
static bool homeNetwork = false;

// The web view's boot: "NVWB" in memory that a software restart leaves as it was, and power on fills at random
static constexpr uint32_t WEB_BOOT_MARK = 0x4E565742;
RTC_NOINIT_ATTR static uint32_t webBootMark;

void web_network_name(char *text, const size_t size) {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(text, size, "NaviPuter-%02X%02X", mac[4], mac[5]);
}

void web_address(char *text, const size_t size) {
    const IPAddress address = homeNetwork ? WiFi.localIP() : WiFi.softAPIP();
    snprintf(text, size, "http://%s/", address.toString().c_str());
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

bool web_on_home_network() {
    return server != nullptr && homeNetwork;
}

bool web_running() {
    return server != nullptr;
}

uint8_t web_stations() {
    return server == nullptr || homeNetwork ? 0 : WiFi.softAPgetStationNum();
}

uint32_t web_requests() {
    return requests;
}

uint64_t web_bytes_sent() {
    return bytesSent;
}


// The routes the layers above give, kept for every start
typedef struct web_route_t {
    const char *path;
    web_handler_t handler;
} web_route_t;

static web_route_t routes[WEB_MOST_ROUTES] = {};
static size_t routeCount = 0;

bool web_route(const char *path, const web_handler_t handler) {
    for (size_t n = 0; n < routeCount; n++) {
        if (strcmp(routes[n].path, path) == 0) {
            routes[n].handler = handler;
            return true;
        }
    }

    if (routeCount >= WEB_MOST_ROUTES) {
        LOG_ERROR("ER2013", "Web: no room for the route %s", path);
        return false;
    }

    routes[routeCount++] = { path, handler };
    return true;
}

// The self test's capture: where a route's answer goes instead of the browser, while it is set
static char *capture = nullptr;
static size_t captureSize = 0;
static size_t captured = 0;
static bool captureFits = true;

void web_capture(char *buffer, const size_t size) {
    capture = buffer;
    captureSize = size;
    captured = 0;
    captureFits = size > 0;

    if (captureFits) {
        buffer[0] = '\0';
    }
}

bool web_capture_end() {
    capture = nullptr;
    return captureFits;
}

bool web_posted() {
    return server != nullptr && capture == nullptr && server->method() == HTTP_POST;
}

void web_reply_begin(const char *contentType) {
    if (capture != nullptr) {
        return;
    }

    requests++;
    server->sendHeader("Cache-Control", "no-cache");
    server->setContentLength(CONTENT_LENGTH_UNKNOWN);
    server->send(200, contentType, "");
}

void web_reply(const char *text) {
    if (capture == nullptr) {
        server->sendContent(text);
        return;
    }

    const size_t length = strlen(text);
    captureFits = captureFits && captured + length < captureSize;

    if (captureFits) {
        memcpy(capture + captured, text, length + 1);
        captured += length;
    }
}

void web_reply_end() {
    if (capture != nullptr) {
        return;
    }

    server->sendContent("");
}

bool web_argument(const char *name, char *text, const size_t size) {
    if (server == nullptr || capture != nullptr || !server->hasArg(name)) {
        return false;
    }

    snprintf(text, size, "%s", server->arg(name).c_str());
    return true;
}

void web_reply_error(const int status, const char *text) {
    if (capture != nullptr) {
        captureFits = false;
        return;
    }

    requests++;
    server->send(status, "text/plain", text);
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
// Files under the served folders that are never served nor listed, named by the layers above (web_withhold)
static constexpr size_t MOST_WITHHELD = 4;
static const char *withheld[MOST_WITHHELD] = {};
static size_t withheldCount = 0;

// Whether a path is withheld: compared without case, as the card's FAT has none
static bool is_withheld(const char *path) {
    for (size_t n = 0; n < withheldCount; n++) {
        if (strcasecmp(path, withheld[n]) == 0) {
            return true;
        }
    }

    return false;
}

void web_withhold(const char *path) {
    if (is_withheld(path)) {
        return;
    }

    if (withheldCount >= MOST_WITHHELD) {
        LOG_ERROR("ER2019", "Web: no room to withhold %s", path);
        return;
    }

    withheld[withheldCount++] = path;
}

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

        if (!plain || written < 0 || (size_t) written >= sizeof(path) || is_withheld(path)) {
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
    // No way round a folder or a withheld file: no parent, no empty or current folder in the path
    const bool roundabout = strstr(path, "..") != nullptr || strstr(path, "//") != nullptr ||
                            strstr(path, "/./") != nullptr;

    if (roundabout || strlen(path) >= WEB_PATH_LENGTH || is_withheld(path)) {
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

bool web_serves(const char *path) {
    return servable(path);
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


// ************** The licences

// /api/licences: the licences of everything in the firmware, each its name and size, README.md first
static void send_licence_list() {
    requests++;
    server->sendHeader("Cache-Control", "no-cache");
    server->setContentLength(CONTENT_LENGTH_UNKNOWN);
    server->send(200, "application/json", "");
    server->sendContent("{\"licences\":[");

    for (size_t n = 0; n < WEB_LICENCE_COUNT; n++) {
        char line[96];
        snprintf(line, sizeof(line), "%s{\"name\":\"%s\",\"size\":%u}", n ? "," : "", WEB_LICENCES[n].name,
                 (unsigned) WEB_LICENCES[n].length);
        server->sendContent(line);
    }

    server->sendContent("]}");
    server->sendContent("");
}

// /licences/<name>: one licence's text, gzipped as the firmware carries it
static void send_licence() {
    requests++;
    const String uri = server->uri();
    const char *name = uri.c_str() + strlen("/licences/");

    for (size_t n = 0; n < WEB_LICENCE_COUNT; n++) {
        if (strcmp(name, WEB_LICENCES[n].name) == 0) {
            server->sendHeader("Content-Encoding", "gzip");
            server->sendHeader("Cache-Control", "no-cache");
            server->send_P(200, "text/plain; charset=utf-8", (const char *) WEB_LICENCES[n].gzipped,
                           WEB_LICENCES[n].gzippedLength);
            return;
        }
    }

    server->send(404, "text/plain", "No such licence");
}


// ************** On and off

/*
 * The home network joined, as a laptop joins it: true once it has given the device an address. Not there, the
 * password not taken, or no address within STATION_WAIT_MS: WiFi off again, for the access point
 */
static bool join_home_network(const char *homeName, const char *homePassword) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(homeName, homePassword);
    const uint32_t start = millis();
    wl_status_t status = WiFi.status();

    while (status != WL_CONNECTED && millis() - start < STATION_WAIT_MS) {
        delay(100);
        status = WiFi.status();
    }

    if (status != WL_CONNECTED) {
        LOG_STATUS("Web: the home network %s not joined in %lu ms, status %d: the access point instead", homeName,
                   (unsigned long) (millis() - start), (int) status);
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        return false;
    }

    LOG_STATUS("Web: on the home network %s in %lu ms", homeName, (unsigned long) (millis() - start));
    return true;
}

static void wifi_off() {
    if (homeNetwork) {
        WiFi.disconnect(true);
    } else {
        WiFi.softAPdisconnect(true);
    }

    WiFi.mode(WIFI_OFF);
    homeNetwork = false;
}

bool web_start(const char *password, const char *homeName, const char *homePassword) {
    if (server != nullptr) {
        return true;
    }

    char name[WEB_NAME_LENGTH];
    web_network_name(name, sizeof(name));
    const uint32_t heapBefore = ESP.getFreeHeap();

    const bool home = homeName != nullptr && homeName[0] != '\0';
    homeNetwork = home && join_home_network(homeName, homePassword != nullptr ? homePassword : "");

    if (!homeNetwork) {
        WiFi.mode(WIFI_AP);
    }

    const bool access = homeNetwork || WiFi.softAP(name, password, ACCESS_POINT_CHANNEL, 0, MOST_STATIONS);

    if (!access) {
        LOG_ERROR("ER2005", "Web: the access point %s could not be started", name);
        WiFi.mode(WIFI_OFF);
        return false;
    }

    server.reset(new (std::nothrow) WebServer(80));

    if (server == nullptr) {
        LOG_ERROR("ER2006", "Web: no memory for the server");
        wifi_off();
        return false;
    }

    requests = 0;
    bytesSent = 0;

    server->on("/", HTTP_GET, send_page);
    server->on("/api/files", HTTP_GET, send_file_list);
    server->on(UriGlob("/files/*"), HTTP_GET, send_file_asked);
    server->on("/api/licences", HTTP_GET, send_licence_list);
    server->on(UriGlob("/licences/*"), HTTP_GET, send_licence);

    for (size_t n = 0; n < routeCount; n++) {
        server->on(routes[n].path, HTTP_ANY, routes[n].handler);
    }

    server->onNotFound(send_other);
    server->begin();

    char address[32];
    web_address(address, sizeof(address));
    LOG_STATUS("Web: on, %s at %s; heap free %u bytes, %u before, largest block %u",
               homeNetwork ? homeName : name, address, (unsigned) ESP.getFreeHeap(), (unsigned) heapBefore,
               (unsigned) ESP.getMaxAllocHeap());
    return true;
}

void web_stop() {
    if (server == nullptr) {
        return;
    }

    server->stop();
    server.reset();
    wifi_off();
    LOG_STATUS("Web: off, %lu requests, %llu bytes of files sent; heap free %u bytes", (unsigned long) requests,
               (unsigned long long) bytesSent, (unsigned) ESP.getFreeHeap());
}

void web_service() {
    if (server == nullptr) {
        return;
    }

    server->handleClient();
}
