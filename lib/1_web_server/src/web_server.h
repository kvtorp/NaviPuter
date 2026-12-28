//
// The web view's server (info/web-view.md, todo 4): the device on the home network or as a WiFi access point,
// serving NaviView, the page made in its own repository and built into the firmware, the files as they are, and what
// the device works out. On only in the web view's own boot: WiFi is off otherwise, for the power and the heap.
//
//     /                  NaviView, gzipped
//     /api/files         the files on the card and in the flash, with their sizes, as JSON
//     /files/<path>      a file, from /sd/navi/ or /flash/navi/, streamed
//     /api/...           what the device works out, as JSON, by the routes the layers above give (web_route)
//
// The licences of everything in the firmware are on the card, /sd/navi/licenses/firmware/, served as files: the
// firmware carries none (the user, 2026-12-27), the release and the source do (tools/card_licences.py)
//

#ifndef NAVIPUTER_WEB_SERVER_H
#define NAVIPUTER_WEB_SERVER_H
#include <stdint.h>
#include <stddef.h>

/*
 * The access point's password, the same on every device and easy to type (the user, 2026-12-27): what it guards is
 * the almanac and the logs, nothing worth a hard one. WPA2 asks for 8 characters at least. And the room for the
 * network's name
 */
constexpr const char *WEB_PASSWORD = "opensesame";
constexpr size_t WEB_NAME_LENGTH = 24;

// What the access point is called: "NaviPuter-" and the last four hex digits of the device's own address
void web_network_name(char *text, size_t size);

// A home network's name and password, as WiFi takes them: the name 32 characters at most, the password 63
constexpr size_t WEB_HOME_NAME_LENGTH = 32;
constexpr size_t WEB_HOME_PASSWORD_LENGTH = 63;

/*
 * WiFi on and the server started. First on the home network, when homeName is given and not empty, joined as any
 * laptop joins it (as Omvendt does, the user's, 2026-12-27): the page then opens from anywhere on that network, the
 * device's address shown. If it is not there or does not take the password within STATION_WAIT_MS, an access point
 * of the device's own name with the password (WPA2, at least 8 characters), as always. The page is the same either
 * way, and needs nothing from the internet. False if neither could be: WiFi is then off again
 */
bool web_start(const char *password, const char *homeName = nullptr, const char *homePassword = nullptr);

// Whether the server is on the home network, not the device's own access point
bool web_on_home_network();

// The server stopped and WiFi off; nothing where it is not on
void web_stop();

/*
 * A file under the served folders never served nor listed, as the settings, which hold the home network's password
 * (the user's access point password is one for all, so anyone near could join and ask). Given before web_start; at
 * most four. The path as the device opens it; compared without case
 */
void web_withhold(const char *path);

// Whether /files/<path> would serve a path, for the self test: under a served folder, by no roundabout way, not withheld
bool web_serves(const char *path);

/*
 * What the device works out, as JSON (info/web-view.md: JSON only for that): a route of the layers above, answered by
 * handler, which writes its answer with web_reply_*. Given before web_start; at most WEB_MOST_ROUTES
 */
constexpr size_t WEB_MOST_ROUTES = 24;
typedef void (*web_handler_t)();
bool web_route(const char *path, web_handler_t handler);

// An answer of a route, streamed: begun once, written in any number of pieces, then ended
void web_reply_begin(const char *contentType);
void web_reply(const char *text);
void web_reply_end();

// An argument of the request a route answers, ?name=value, into text; false if it has none
bool web_argument(const char *name, char *text, size_t size);

// A route's answer that it cannot give: the status, such as 503, and a line of text
void web_reply_error(int status, const char *text);

/*
 * For the self test: a route's answer kept in buffer instead of sent, from web_capture until web_capture_end, which
 * says whether it fitted, ended with a zero. Neither the server nor WiFi need be on
 */
void web_capture(char *buffer, size_t size);
bool web_capture_end();

bool web_running();

// On every pass of the main loop while on: the requests answered
void web_service();

// How many browsers' devices have joined the access point now; on the home network, 0
uint8_t web_stations();

// How many requests have been answered since the start, and how many bytes of files sent
uint32_t web_requests();
uint64_t web_bytes_sent();

// Whether the request a route answers was a POST, as a change asked for is
bool web_posted();

// The page's address on the network: "http://192.168.4.1/" on the access point, the home network's own otherwise
void web_address(char *text, size_t size);

/*
 * The web view runs in a boot of its own (2026-12-26): WiFi needs 56 KB of the heap, which a device that has built its
 * indexes, waypoints and menus does not have to spare, the network stack then failing in the middle of the page. So the
 * web view's entry marks the next restart as the web view's, in memory a software restart keeps, and restarts; that
 * boot mounts the card and the flash, reads the settings, and serves, nothing else. Leaving it restarts the device as
 * it always starts.
 */
void web_boot_mark();

// True in a boot the mark asked for: a software restart with the mark set. Read once, the mark then cleared, so that
// any other restart after it, a crash or Esc, starts the device as always
bool web_boot_marked();

#endif //NAVIPUTER_WEB_SERVER_H
