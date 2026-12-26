//
// The web view's server (info/web-view.md, todo 4): the device as a WiFi access point, serving NaviView, the page
// made in its own repository and built into the firmware, and the data files as they are, byte for byte, for the
// page to read and check by NaviFication's definitions. On only while the web view's page is open: WiFi is off
// otherwise, for the power and the heap.
//
//     /                  NaviView, gzipped
//     /api/files         the files on the card and in the flash, with their sizes, as JSON
//     /files/<path>      a file, from /sd/navi/ or /flash/navi/, streamed
//

#ifndef NAVIPUTER_WEB_SERVER_H
#define NAVIPUTER_WEB_SERVER_H
#include <stdint.h>
#include <stddef.h>

// The longest WPA2 password the device makes, and the room for the network's name
constexpr size_t WEB_PASSWORD_LENGTH = 10;
constexpr size_t WEB_NAME_LENGTH = 24;

// What the access point is called: "NaviPuter-" and the last four hex digits of the device's own address
void web_network_name(char *text, size_t size);

/*
 * WiFi on as an access point of that name, with the password (WPA2, at least 8 characters), and the server started.
 * False if either could not be: WiFi is then off again
 */
bool web_start(const char *password);

// The server stopped and WiFi off; nothing where it is not on
void web_stop();

bool web_running();

// On every pass of the main loop while on: the requests answered
void web_service();

// How many browsers' devices have joined the network now
uint8_t web_stations();

// How many requests have been answered since the start, and how many bytes of files sent
uint32_t web_requests();
uint64_t web_bytes_sent();

// The page's address on the network: "http://192.168.4.1/"
void web_address(char *text, size_t size);

/*
 * The page's copy on the card, /sd/navi/naviview.html (the user, 2026-12-26): the page as this firmware carries it,
 * for a browser to open from a card reader and read the card's files without the device. Written only where it is
 * missing or differs, through a file beside it renamed into place; made again by the firmware whenever it differs, so
 * it keeps no copies of its own. True when the card holds it as it is. Called at startup, with the card in use
 */
bool web_page_to_card();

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
