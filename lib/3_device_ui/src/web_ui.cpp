#include "device_ui.h"
#include <web_server.h>
#include <persistence.h>
#include <logging.h>
#include <system_store.h>
#include <esp_random.h>
#include <string.h>

// The password's letters: none that the eye takes for another on the small screen, as 0 and o, 1, l and i
static const char PASSWORD_LETTERS[] = "abcdefghjkmnpqrstuvwxyz23456789";

// How often the page looks again at who has joined and what has been asked: not on every request, which would slow
// the files going out
static constexpr uint32_t REDRAW_MS = 1000;

/*
 * The web view's password: made the first time, from the hardware's random numbers, and kept with the settings, so
 * that a device once joined joins again. False if none could be kept: one is made for this time alone
 */
static bool web_password(char *password, const size_t size) {
    const file_string kept = Persistence.getWebPassword();

    if (strlen(kept.buffer) >= 8) {
        snprintf(password, size, "%s", kept.buffer);
        return true;
    }

    file_string made;

    for (size_t n = 0; n < WEB_PASSWORD_LENGTH; n++) {
        made.buffer[n] = PASSWORD_LETTERS[esp_random() % (sizeof(PASSWORD_LETTERS) - 1)];
    }

    Persistence.setWebPassword(made);
    const bool saved = save_persistence();
    snprintf(password, size, "%s", made.buffer);

    if (!saved) {
        LOG_ERROR("ER2007", "Web: the password could not be kept; it holds until a restart");
    }

    LOG_STATUS("Web: a password made");
    return saved;
}

// The health kept, the two lines shown, and the device restarted: into the web view's boot when it is marked
static void restart_device(const char *first, const char *second) {
    screen.clearScreen();
    screen.println(first);
    screen.println(second);
    screen.update();

    save_medium_health();
    save_changed_health();
    LOG_STATUS("Web view: %s, %s", first, second);
    delay(300);
    esp_restart();
}

void WebView::enter() {
    if (!ownBoot) {
        web_boot_mark();
        restart_device("Restarting into", "the web view");
        return;
    }

    if (!on) {
        char password[FILE_STRING_LENGTH + 1];
        web_password(password, sizeof(password));
        on = web_start(password);
    }

    if (!on) {
        screen.clearScreen();
        screen.println("WiFi could not be");
        screen.println("started");
        screen.println();
        screen.println("Esc: restart");
        screen.update();
        return;
    }

    draw();
}

/*
 * WiFi off, then a restart into the device as it always starts (the user, 2026-12-26): nothing of the web view's boot
 * is kept but the health, and the device is made for being switched off and on
 */
void WebView::notifyEsc() {
    web_stop();
    on = false;
    restart_device("WiFi off", "Restarting");
}

void WebView::service() {
    if (!on) {
        return;
    }

    web_service();

    const uint32_t now = millis();
    const bool due = now - drawnAt >= REDRAW_MS;
    const bool changed = due && (web_stations() != stations || web_requests() != requests);

    if (changed && keys.current() == this) {
        draw();
    }
}

void WebView::draw() {
    stations = web_stations();
    requests = web_requests();
    drawnAt = millis();

    screen.clearScreen();

    if (stations == 0) {
        char name[WEB_NAME_LENGTH];
        web_network_name(name, sizeof(name));
        const file_string password = Persistence.getWebPassword();

        screen.println("WiFi on. Join:");
        screen.println(name);
        screen.println("Password:");
        screen.println(password.buffer);
        screen.println();
        screen.println();
        screen.println("Esc: WiFi off");
        screen.update();
        return;
    }

    char address[32];
    web_address(address, sizeof(address));
    const double sent = (double) web_bytes_sent() / 1e6;

    screen.printf("%u joined. Open\n", (unsigned) stations);
    screen.println(address);
    screen.println("in a browser");
    screen.println();
    screen.printf("Asked %lu times\n", (unsigned long) requests);
    screen.printf("Sent %.1f MB\n", sent);
    screen.println("Esc: WiFi off");
    screen.update();
}
