#include "device_ui.h"
#include <web_server.h>
#include <persistence.h>
#include <logging.h>
#include <system_store.h>
#include <deviation.h>
#include <compass_log.h>
#include <ephemeris_files.h>
#include <device_clock.h>
#include <math.h>
#include <cJSON.h>
#include <memory>
#include <new>
#include <self_test.h>
#include <records.h>
#include <string.h>

// How often the page looks again at who has joined and what has been asked: not on every request, which would slow
// the files going out
static constexpr uint32_t REDRAW_MS = 1000;


// ************** The home network: /api/network

/*
 * GET: the home network the web view joins first, its name, never its password, and whether the device is on it now.
 * POST name and password: that network kept with the settings, from the next web view on; an empty name for none, the
 * access point alone. The password 8 to 63 characters, or none for an open network
 */
static void send_network() {
    char name[WEB_HOME_NAME_LENGTH + 8] = {};
    char password[WEB_HOME_PASSWORD_LENGTH + 8] = {};
    const bool change = web_posted();

    if (change) {
        web_argument("name", name, sizeof(name));
        web_argument("password", password, sizeof(password));
        const size_t nameLength = strlen(name);
        const size_t passwordLength = strlen(password);
        const bool fits = nameLength <= WEB_HOME_NAME_LENGTH && passwordLength <= WEB_HOME_PASSWORD_LENGTH &&
                          (passwordLength == 0 || passwordLength >= 8);

        if (!fits) {
            web_reply_error(400, "A network's name is at most 32 characters, its password none or 8 to 63");
            return;
        }

        Persistence.setHomeNetwork(name, password);
        const bool saved = save_persistence();

        if (!saved) {
            LOG_ERROR("ER2014", "Web: the home network could not be kept");
            web_reply_error(503, "The settings could not be saved");
            return;
        }

        LOG_STATUS("Web: the home network now %s", name[0] != '\0' ? name : "none");
    }

    char kept[WEB_HOME_NAME_LENGTH + 1];
    char keptPassword[WEB_HOME_PASSWORD_LENGTH + 1];
    Persistence.getHomeNetwork(kept, sizeof(kept), keptPassword, sizeof(keptPassword));
    char quoted[WEB_HOME_NAME_LENGTH * 2 + 1];
    size_t at = 0;

    // The name inside a JSON string: quotes and backslashes escaped, control characters left out
    for (const char *c = kept; *c != '\0' && at + 2 < sizeof(quoted); c++) {
        if (*c == '"' || *c == '\\') {
            quoted[at++] = '\\';
        }

        if ((uint8_t) *c >= 0x20) {
            quoted[at++] = *c;
        }
    }

    quoted[at] = '\0';

    char line[WEB_HOME_NAME_LENGTH * 2 + 96];
    snprintf(line, sizeof(line), "{\"home\":\"%s\",\"onHome\":%s,\"withPassword\":%s,\"saved\":%s}", quoted,
             web_on_home_network() ? "true" : "false", keptPassword[0] != '\0' ? "true" : "false",
             change ? "true" : "false");
    web_reply_begin("application/json");
    web_reply(line);
    web_reply_end();
}


// ************** The deviation card (todo 4.3): /api/deviation

// Degrees into [0, 360)
static double heading(const double degrees) {
    const double h = fmod(degrees, 360.0);
    return h < 0 ? h + 360.0 : h;
}

// Degrees into (-180, 180]
static double signed_degrees(const double degrees) {
    const double h = heading(degrees);
    return h > 180.0 ? h - 360.0 : h;
}

// The steps of a deviation card's table
static constexpr int CARD_STEP = 15;

// A name as JSON text: a quote or a backslash, which no body's name has, made a question mark rather than escaped
static void plain_name(char *name) {
    for (char *c = name; *c != '\0'; c++) {
        *c = *c == '"' || *c == '\\' || (uint8_t) *c < 0x20 ? '?' : *c;
    }
}

static void reply_curve(const deviation_curve_t &curve) {
    char line[200];
    const double *k = curve.coefficients;
    snprintf(line, sizeof(line),
             "\"curve\":{\"terms\":%u,\"coefficients\":[%.4f,%.4f,%.4f,%.4f,%.4f],\"observations\":%lu,"
             "\"rms\":%.4f,\"largest\":%.4f,\"checked\":%s},", (unsigned) curve.terms, k[0], k[1], k[2], k[3], k[4],
             (unsigned long) curve.observations, curve.rms, curve.largest, curve.checked ? "true" : "false");
    web_reply(line);

    // By the compass heading, as a deviation card has it, and to steer by: the compass heading of each magnetic one
    web_reply("\"table\":[");

    for (int h = 0; h < 360; h += CARD_STEP) {
        const double deviation = curve_deviation(curve, h);
        snprintf(line, sizeof(line), "%s{\"compass\":%d,\"deviation\":%.4f,\"magnetic\":%.4f}", h ? "," : "", h,
                 deviation, heading(h + deviation));
        web_reply(line);
    }

    web_reply("],\"steer\":[");

    for (int m = 0; m < 360; m += CARD_STEP) {
        const double compass = heading(compass_from_magnetic(curve, m));
        snprintf(line, sizeof(line), "%s{\"magnetic\":%d,\"compass\":%.4f,\"deviation\":%.4f}", m ? "," : "", m,
                 compass, signed_degrees(m - compass));
        web_reply(line);
    }

    web_reply("],");
}

// The observations of the log, each with its deviation, and its residual against the curve where it is in it
static void reply_log(const deviation_curve_t &curve, const bool found) {
    char line[320];
    web_reply("\"log\":[");

    const bool opened = compassLog.begin();
    const uint32_t count = opened ? compassLog.count() : 0;
    bool first = true;

    for (uint32_t slot = 0; slot < count; slot++) {
        compass_observation_t o;

        if (!compassLog.get(slot, &o)) {
            continue;
        }

        const double deviation = observation_deviation(o);
        const bool fitted = found && o.used;
        const double residual = fitted ? signed_degrees(deviation - curve_deviation(curve, o.compass)) : 0;
        file_string name = {};

        if (o.kind == COMPASS_BODY) {
            name = starNames.getName(o.body);
            plain_name(name.buffer);
        }

        snprintf(line, sizeof(line),
                 "%s{\"slot\":%lu,\"kind\":\"%s\",\"used\":%s,\"compass\":%.4f,\"reference\":%.4f,"
                 "\"variation\":%.4f,\"deviation\":%.4f,\"residual\":%s,\"body\":\"%s\",\"julianDate\":%.6f,"
                 "\"latitude\":%.5f,\"longitude\":%.5f}", first ? "" : ",", (unsigned long) slot,
                 o.kind == COMPASS_BODY ? "body" : "card", o.used ? "true" : "false", o.compass, o.reference,
                 o.variation, deviation, fitted ? String(residual, 4).c_str() : "null", name.buffer, o.julianDate,
                 o.latitude, o.longitude);
        web_reply(line);
        first = false;
    }

    compassLog.end();
    snprintf(line, sizeof(line), "],\"logRead\":%s", opened ? "true" : "false");
    web_reply(line);
}

/*
 * The deviation card as the device works it out, its own code giving every number (info/web-view.md: JSON only for
 * what the device works out): the curve and its fit, the table at 15 degrees by the compass heading and to steer by,
 * the observations behind it. The page draws and prints it
 */
static void send_deviation() {
    deviation_curve_t curve;
    const bool found = deviation_curve(&curve);
    char line[96];

    web_reply_begin("application/json");
    snprintf(line, sizeof(line), "{\"device\":\"%012llx\",\"now\":%.6f,", (unsigned long long) device_id(),
             get_now().julianDate);
    web_reply(line);

    if (found) {
        reply_curve(curve);
    } else {
        web_reply("\"curve\":null,\"table\":[],\"steer\":[],");
    }

    reply_log(curve, found);
    web_reply("}");
    web_reply_end();
    LOG_STATUS("Web: the deviation card, %u terms", (unsigned) curve.terms);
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
        web_route("/api/deviation", send_deviation);
        web_route("/api/network", send_network);
        web_api_routes();
        web_logs_routes();
        web_sky_routes();
        web_plan_routes();
        web_state_routes();
        web_places_routes();
        web_calculate_routes();
        web_almanac_routes();
        web_twilight_routes();
        web_routes_routes();
        // The settings hold the home network's password
        web_withhold(PERSISTENCE_FILE);
        char homeName[WEB_HOME_NAME_LENGTH + 1];
        char homePassword[WEB_HOME_PASSWORD_LENGTH + 1];
        Persistence.getHomeNetwork(homeName, sizeof(homeName), homePassword, sizeof(homePassword));

        if (homeName[0] != '\0') {
            screen.clearScreen();
            screen.println("Joining");
            screen.println(homeName);
            screen.println();
            screen.println("Else the device's");
            screen.println("own WiFi");
            screen.update();
        }

        on = web_start(WEB_PASSWORD, homeName, homePassword);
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
    // A code to clear the result log counts down on the screen, once a second, and goes when spent or over
    uint32_t code = 0, results = 0, seconds = 0;
    const bool coded = web_clear_code_shown(&code, &results, &seconds);
    const bool changed = due && (web_stations() != stations || web_requests() != requests || coded || codeShown);

    if (changed && keys.current() == this) {
        draw();
    }
}

void WebView::draw() {
    stations = web_stations();
    requests = web_requests();
    drawnAt = millis();

    screen.clearScreen();
    uint32_t code = 0, results = 0, seconds = 0;
    codeShown = web_clear_code_shown(&code, &results, &seconds);

    // Whoever clears the result log from a page must stand here to read the code
    if (codeShown) {
        screen.println("The web page asks to");
        screen.printf("clear %lu results\n", (unsigned long) results);
        screen.println("To clear, type there");
        screen.printf("    %03lu %03lu\n", (unsigned long) (code / 1000), (unsigned long) (code % 1000));
        screen.printf("For %lu more seconds\n", (unsigned long) seconds);
        screen.println("Else nothing happens");
        screen.println("Esc: WiFi off");
        screen.update();
        return;
    }

    char address[32];
    web_address(address, sizeof(address));
    const double sent = (double) web_bytes_sent() / 1e6;

    if (web_on_home_network()) {
        char homeName[WEB_HOME_NAME_LENGTH + 1];
        char homePassword[WEB_HOME_PASSWORD_LENGTH + 1];
        Persistence.getHomeNetwork(homeName, sizeof(homeName), homePassword, sizeof(homePassword));

        screen.println("On the WiFi");
        screen.println(homeName);
        screen.println("Open in a browser");
        screen.println(address);
        screen.printf("Asked %lu times\n", (unsigned long) requests);
        screen.printf("Sent %.1f MB\n", sent);
        screen.println("Esc: WiFi off");
        screen.update();
        return;
    }

    if (stations == 0) {
        char name[WEB_NAME_LENGTH];
        web_network_name(name, sizeof(name));
        screen.println("WiFi on. Join:");
        screen.println(name);
        screen.println("Password:");
        screen.println(WEB_PASSWORD);
        screen.println();
        screen.println();
        screen.println("Esc: WiFi off");
        screen.update();
        return;
    }

    screen.printf("%u joined. Open\n", (unsigned) stations);
    screen.println(address);
    screen.println("in a browser");
    screen.println();
    screen.printf("Asked %lu times\n", (unsigned long) requests);
    screen.printf("Sent %.1f MB\n", sent);
    screen.println("Esc: WiFi off");
    screen.update();
}


// ************** The self test of the deviation card

// The card entry of a curve of every term, as the compass log's test has it: an engine aft, a steel tank to starboard
static constexpr double CARD_TEST_TERMS[DEVIATION_MOST_TERMS] = { 1.0, 3.0, -2.0, 0.5, -0.3 };

static double card_test_deviation(const double compass) {
    const double h = compass * M_PI / 180.0;
    const double *k = CARD_TEST_TERMS;
    return k[0] + k[1] * sin(h) + k[2] * cos(h) + k[3] * sin(2 * h) + k[4] * cos(2 * h);
}

static bool card_test_entry(const double compass, const double deviation) {
    compass_observation_t observation;
    observation.kind = COMPASS_CARD;
    observation.compass = compass;
    observation.reference = compass + deviation;
    return compassLog.add(&observation);
}

// The JSON's numbers held against the device's own functions, to the 4 decimals it gives
static void check_card_json(self_test_t *test, const cJSON *card) {
    static constexpr double PRINTED = 1e-4;
    const cJSON *curve = cJSON_GetObjectItem(card, "curve");
    const cJSON *coefficients = cJSON_GetObjectItem(curve, "coefficients");
    double worst = 0;

    for (int i = 0; i < DEVIATION_MOST_TERMS; i++) {
        const cJSON *value = cJSON_GetArrayItem(coefficients, i);
        worst = fmax(worst, value == nullptr ? INFINITY : fabs(value->valuedouble - CARD_TEST_TERMS[i]));
    }

    check_true(test, "deviation card: 5 terms from 8 observations, checked",
               cJSON_GetObjectItem(curve, "terms")->valueint == 5 &&
               cJSON_GetObjectItem(curve, "observations")->valueint == 8 &&
               cJSON_IsTrue(cJSON_GetObjectItem(curve, "checked")));
    check_at_most(test, "deviation card: A to E as fitted", worst, PRINTED, "degrees");

    const cJSON *table = cJSON_GetObjectItem(card, "table");
    const cJSON *steer = cJSON_GetObjectItem(card, "steer");
    double worstTable = 0;
    double worstSteer = 0;

    for (int n = 0; n < 24; n++) {
        const cJSON *row = cJSON_GetArrayItem(table, n);
        const cJSON *way = cJSON_GetArrayItem(steer, n);

        if (row == nullptr || way == nullptr) {
            worstTable = INFINITY;
            break;
        }

        const double compass = cJSON_GetObjectItem(row, "compass")->valuedouble;
        const double deviation = cJSON_GetObjectItem(row, "deviation")->valuedouble;
        worstTable = fmax(worstTable, fabs(compass - 15 * n) + fabs(deviation - card_test_deviation(compass)));

        // To steer magnetic M, the compass heading C whose deviation brings it to M
        const double magnetic = cJSON_GetObjectItem(way, "magnetic")->valuedouble;
        const double steered = cJSON_GetObjectItem(way, "compass")->valuedouble;
        worstSteer = fmax(worstSteer, fabs(signed_degrees(steered + card_test_deviation(steered) - magnetic)));
    }

    check_true(test, "deviation card: 24 rows of each table", cJSON_GetArraySize(table) == 24 &&
               cJSON_GetArraySize(steer) == 24);
    check_at_most(test, "deviation card: the table by the compass, every 15 degrees", worstTable, PRINTED, "degrees");
    check_at_most(test, "deviation card: the table to steer by, every 15 degrees", worstSteer, 2 * PRINTED, "degrees");

    // The misread entry, left out, has no residual; the others none to speak of
    const cJSON *log = cJSON_GetObjectItem(card, "log");
    const cJSON *misread = cJSON_GetArrayItem(log, 8);
    double worstResidual = 0;

    for (int n = 0; n < 8; n++) {
        const cJSON *residual = cJSON_GetObjectItem(cJSON_GetArrayItem(log, n), "residual");
        worstResidual = fmax(worstResidual, cJSON_IsNumber(residual) ? fabs(residual->valuedouble) : INFINITY);
    }

    check_true(test, "deviation card: 9 observations, the misread left out without a residual",
               cJSON_GetArraySize(log) == 9 && cJSON_IsFalse(cJSON_GetObjectItem(misread, "used")) &&
               cJSON_IsNull(cJSON_GetObjectItem(misread, "residual")) &&
               fabs(cJSON_GetObjectItem(misread, "deviation")->valuedouble - 20) < PRINTED);
    check_at_most(test, "deviation card: the residuals of those in the curve", worstResidual, PRINTED, "degrees");
}

static void wrap_test_deviation_card(self_test_t *test, char *buffer, const size_t size) {
    bool added = compassLog.begin() && compassLog.clear();

    for (int heading = 0; heading < 360; heading += 45) {
        added = added && card_test_entry(heading, card_test_deviation(heading));
    }

    added = added && card_test_entry(100, 20) && compassLog.setUsed(8, false);
    compassLog.end();
    check_true(test, "deviation card: 8 card entries and a misread one left out", added);

    web_capture(buffer, size);
    send_deviation();
    const bool fitted = web_capture_end();
    cJSON *card = fitted ? cJSON_Parse(buffer) : nullptr;
    check_true(test, "deviation card: /api/deviation answers JSON", card != nullptr);

    if (card != nullptr) {
        check_card_json(test, card);
        cJSON_Delete(card);
    }

    // Without observations: no curve, empty tables, still JSON
    const bool cleared = compassLog.begin() && compassLog.clear();
    compassLog.end();
    web_capture(buffer, size);
    send_deviation();
    const bool emptyFitted = web_capture_end();
    cJSON *empty = cleared && emptyFitted ? cJSON_Parse(buffer) : nullptr;
    check_true(test, "deviation card: an empty log, no curve and no rows", empty != nullptr &&
               cJSON_IsNull(cJSON_GetObjectItem(empty, "curve")) &&
               cJSON_GetArraySize(cJSON_GetObjectItem(empty, "table")) == 0 &&
               cJSON_GetArraySize(cJSON_GetObjectItem(empty, "log")) == 0);
    cJSON_Delete(empty);
}

void test_deviation_card(self_test_t *test) {
    static constexpr size_t CARD_JSON_SIZE = 8192;
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[CARD_JSON_SIZE]);
    const bool switched = buffer != nullptr && use_self_test_files(true);

    if (check_true(test, "deviation card: memory, and the self test's files in use", switched)) {
        unlink_own_file(compassLog.path());
        wrap_test_deviation_card(test, buffer.get(), CARD_JSON_SIZE);
        unlink_own_file(compassLog.path());
    }

    use_self_test_files(false);
}


// ************** The self test of the home network

/*
 * A name and password of the longest kept and read back whole, the answer of /api/network naming it and never giving
 * the password, and the navigator's own put back as it was, unsaved
 */
void test_home_network(self_test_t *test) {
    char ownName[WEB_HOME_NAME_LENGTH + 1];
    char ownPassword[WEB_HOME_PASSWORD_LENGTH + 1];
    Persistence.getHomeNetwork(ownName, sizeof(ownName), ownPassword, sizeof(ownPassword));

    char longName[WEB_HOME_NAME_LENGTH + 1];
    char longPassword[WEB_HOME_PASSWORD_LENGTH + 1];
    memset(longName, 'n', WEB_HOME_NAME_LENGTH);
    longName[WEB_HOME_NAME_LENGTH] = '\0';
    memset(longPassword, 'p', WEB_HOME_PASSWORD_LENGTH);
    longPassword[WEB_HOME_PASSWORD_LENGTH] = '\0';

    Persistence.setHomeNetwork(longName, longPassword);
    char name[WEB_HOME_NAME_LENGTH + 1];
    char password[WEB_HOME_PASSWORD_LENGTH + 1];
    Persistence.getHomeNetwork(name, sizeof(name), password, sizeof(password));
    check_true(test, "home network: the longest name kept whole", strcmp(name, longName) == 0);
    check_true(test, "home network: the longest password kept whole", strcmp(password, longPassword) == 0);

    Persistence.setHomeNetwork("Harbour \"Wi\\Fi\"", "secret-word");
    char answer[256];
    web_capture(answer, sizeof(answer));
    send_network();
    const bool fitted = web_capture_end();
    cJSON *json = fitted ? cJSON_Parse(answer) : nullptr;
    const cJSON *home = cJSON_GetObjectItem(json, "home");
    check_true(test, "/api/network: the name, its quotes and backslash escaped",
               cJSON_IsString(home) && strcmp(home->valuestring, "Harbour \"Wi\\Fi\"") == 0);
    check_true(test, "/api/network: with a password, never the password itself",
               cJSON_IsTrue(cJSON_GetObjectItem(json, "withPassword")) && strstr(answer, "secret") == nullptr);
    check_true(test, "/api/network: not on it, nothing saved", cJSON_IsFalse(cJSON_GetObjectItem(json, "onHome")) &&
               cJSON_IsFalse(cJSON_GetObjectItem(json, "saved")));
    cJSON_Delete(json);

    // Kept scrambled, its length hidden; a borrowed card's password cleared, its name kept; this device's left be
    uint8_t kept[WEB_HOME_PASSWORD_LENGTH + 1];
    Persistence.getHomePasswordAsKept(kept, sizeof(kept));
    size_t zeros = 0;

    for (size_t n = 0; n < sizeof(kept); n++) {
        zeros += kept[n] == 0 ? 1 : 0;
    }

    check_true(test, "home password: kept scrambled, the text not on the card",
               memmem(kept, sizeof(kept), "secret", 6) == nullptr);
    check_true(test, "home password: its length not shown by zeros after it", zeros < 8);
    check_true(test, "home password: this device's card left as it is", !Persistence.adoptHomeNetwork(false));
    check_true(test, "home password: a borrowed card's changed", Persistence.adoptHomeNetwork(true));
    Persistence.getHomeNetwork(name, sizeof(name), password, sizeof(password));
    check_true(test, "home password: a borrowed card's cleared, the name kept",
               password[0] == '\0' && strcmp(name, "Harbour \"Wi\\Fi\"") == 0);

    Persistence.setHomeNetwork("", "");
    Persistence.getHomeNetwork(name, sizeof(name), password, sizeof(password));
    check_true(test, "home network: none, cleared", name[0] == '\0' && password[0] == '\0');

    Persistence.setHomeNetwork(ownName, ownPassword);

    // The settings, which hold the home password, withheld from /files however they are asked for
    web_withhold(PERSISTENCE_FILE);
    check_true(test, "/files: the settings withheld", !web_serves(PERSISTENCE_FILE));
    check_true(test, "/files: the settings withheld in capitals too", !web_serves("/sd/navi/PERSIST.BIN"));
    check_true(test, "/files: no way round by // or /./",
               !web_serves("/sd/navi//persist.bin") && !web_serves("/sd/navi/./persist.bin"));
    check_true(test, "/files: a data file served", web_serves("/sd/navi/1/stars.bin"));
}
