//
// The screens of the device itself: its clock, its health, the self test, the file check and repair, and its
// maintenance: the vitals, the logging destination and the flash span
//

#ifndef NAVIPUTER_DEVICE_UI_H
#define NAVIPUTER_DEVICE_UI_H

#include <screen.h>
#include <self_test.h>
#include <stars_types.h>
#include <persistence_types.h>
#include <waypoint_types.h>
#include <routes.h>
#include <nearby.h>


class DisplayDate : public CalculationBase {
public:
    DisplayDate() : CalculationBase("Display Date") { }

protected:
    void enter() override;
};


class DisplayTime : public CalculationBase {
public:
    DisplayTime() : CalculationBase("Display Time") { }

protected:
    void enter() override;
};


// Now, as the navigator set it, on a value page (info/menus.md): the date with its weekday, and the time, UTC. Not a
// running clock (device_clock.h); its keys set the date and the time
class NowValue : public ValuePage {
public:
    NowValue() : ValuePage("Now") { }

protected:
    uint8_t describe() override;
};


class DateWizard : public WizardBase {
public:
    DateWizard() : WizardBase("Set date") { }

    void resume() override;

protected:
    void enter() override;

private:
    DateInput dateInput{"UTC date"};
};


class TimeWizard : public WizardBase {
public:
    TimeWizard() : WizardBase("Set time") { }

    void resume() override;

protected:
    void enter() override;

private:
    TimeInput timeInput{"UTC time"};
};


/*
 * Runs every check of the self test: the maths, the files on the card, the almanac and the horizon against outside
 * references, and fixes from made-up sights. Each check is a line of the log, PASS or FAIL with its values; the screen
 * shows the count per suite. The fixes use the self test's own working files, never the navigator's
 */
class SelfTest : public CalculationBase {
public:
    SelfTest() : CalculationBase("Self test") { }

protected:
    void enter() override;
};

/*
 * Reads every file the navigation needs through, every copy of the data files on its own (file_check.h); the
 * background information is Background check's. Copies found damaged are marked,
 * and repaired at once, as File repair does. The screen shows the counts, Serial the details
 */
class FileCheck : public CalculationBase {
public:
    FileCheck() : CalculationBase("File check") { }

protected:
    void enter() override;
};

/*
 * Reads the background information through, the collections' files in every copy on the card (file_check.h), apart
 * from File check as it takes long. Copies found damaged are marked, and repaired at once
 */
class BackgroundCheck : public CalculationBase {
public:
    BackgroundCheck() : CalculationBase("Background check") { }

protected:
    void enter() override;
};

// Repairs what the last file check, or a read, marked damaged, and nothing else
class FileRepair : public CalculationBase {
public:
    FileRepair() : CalculationBase("File repair") { }

protected:
    void enter() override;
};

/*
 * The health of the device and its data files, as the system store keeps it: the card, the boots, the last self test
 * and file check, the read errors and repairs, and every copy of every data file. Pages turned with ; and .
 */
class HealthScreen : public View {
public:
    HealthScreen() : View("Health") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    uint32_t page = 0;

    void draw();
};


/*
 * At startup, before any file is opened: for each low-loss file whose flash copy is newer than the card's, as after a
 * voyage without the card, 1 keeps the card's, 2 takes the flash's, 3 clears both (own_choices_pending, file_check.h),
 * each after a question saying what is lost, which 0 answers. Esc leaves them all for the next startup, the card's in
 * use until then
 */
class OwnFileChoice : public Page {
public:
    OwnFileChoice() : Page("Own files") { }

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    // Esc pressed: the choices wait for the next startup
    bool postponed = false;

protected:
    void enter() override;

private:
    // Each choice loses a copy, so each asks first: 0 carries it out, 1 or Esc goes back to the choices
    bool confirming = false;
    char pending = '1';   // The choice's digit

    void draw();
    void ask();
};

/*
 * At startup, a card holding another device's waypoints or routes: asked before anything of it is used, as a card
 * put in by mistake, or one that has been about, is better caught than merged. 1 or Esc: not the card, the device
 * starts without it; 0: merged, and the result written back to the card. Then what the merge did, until Enter
 */
class CardMerge : public Page {
public:
    CardMerge() : Page("Card merge") { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    void notifyEsc() override;

    // While merging, and what it did after
    void showMerging();
    void showResult();

    bool answered = false;
    bool agreed = false;
    bool seen = false;      // The result read: Enter

protected:
    void enter() override;

private:
    bool showingResult = false;
};


// ************** Maintenance

// The vitals, read: what the Vitals screen and the web view's /api/vitals show
typedef struct vitals_t {
    int16_t batteryMillivolts = -1;     // -1 until the battery has been measured, shortly after boot
    int32_t batteryLevel = -1;          // percent
    uint32_t flashFree = 0;
    uint32_t flashTotal = 0;
    bool card = false;
    uint64_t cardFree = 0;
    uint64_t cardTotal = 0;
    char flashYears[16] = "-";          // the planets' years in each set of copies, "-" for none
    char cardYears[16] = "-";
} vitals_t;

void read_vitals(vitals_t *vitals);

/*
 * The vitals of the device: the room left in the flash, the battery, the card and the room on it, and the years of
 * the planets in the flash and on the card
 */
class VitalsScreen : public CalculationBase {
public:
    VitalsScreen() : CalculationBase("Vitals") { }

protected:
    void enter() override;
};

/*
 * Where the log goes: 1 Serial, 2 SD (a file on the card, appended to), 3 None. Chosen and kept at once; other keys
 * do nothing, Esc leaves. SD without a card logs to the default instead: Serial in a debug build, nowhere in a release
 */
class LoggingChoice : public View {
public:
    LoggingChoice() : View("Logging") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    void draw();
};

/*
 * Day or night for the screen: 1 Day, 2 Night, red and dimmed for eyes adapted to the dark (Screen::setNight); - and =
 * the backlight of the mode shown. Chosen and kept at once; other keys do nothing, Esc leaves. The start screen does
 * the same with Esc and - and =, to be found in the dark or in the sun. A plain place in the Device menu until the menu redesign
 */
class NightChoice : public View {
public:
    NightChoice() : View("Night mode") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    void draw();
};

// The screen as the navigator last chose it, day or night, and each one's backlight: at the start
void apply_night_mode();

// Day or night, set and kept
void set_night_mode(bool night);

// The backlight of the mode shown a step brighter, 1, or dimmer, -1, and kept
void step_backlight(int32_t step);

/*
 * The years of the planets, and of the eclipses of Jupiter's moons, kept in the flash, the copy that survives losing the
 * card: shows the flash's span and the
 * card's, asks for the first year and the last, within the card's, checks that the flash has room for them, and after
 * 0 rebuilds the flash copy from the card's copies; 1 keeps it as it is. Esc leaves at any point before the rebuild
 */
class FlashSpanWizard : public WizardBase {
public:
    bool takesTyping() const override { return true; }

    FlashSpanWizard() : WizardBase("Flash span") { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

protected:
    void enter() override;

private:
    enum {
        FIRST_YEAR,
        LAST_YEAR,
        CONFIRM,
        DONE
    } state = FIRST_YEAR;

    uint32_t cardStart = 0;     // The card's span, Julian days
    uint32_t cardDays = 0;
    uint32_t firstYear = 0;
    uint32_t lastYear = 0;
    uint32_t spanStart = 0;     // The years chosen, Julian days
    uint32_t spanDays = 0;

    void askYear();
    void checkSpan();
    void build();
};

/*
 * Device > Maintenance > Format flash (the user, 2026-12-23): the flash formatted, guarded as a deletion is, and made
 * again from the card. A flash that does not mount is never formatted unasked, at the boot or anywhere: this is the one
 * way. Not without the card, which it is made from. The device restarts after formatting; its startup puts the
 * navigator's own files and its store back from the card's copies, and the way in offers the file check, whose repair
 * makes the masters again (the planets over one year: Flash span chooses others)
 */
class FormatFlash : public GuardedAction {
public:
    FormatFlash() : GuardedAction("Format flash") { }

protected:
    bool ask(char *text, size_t size) override;

    const char *verb() const override { return "Format"; }

    void act() override;
};

/*
 * A call to the user, from the PC over Serial in a debug build (serial_files.h, SAY): the text in letters as large as
 * fit, flashing a few times, then held at full backlight until a key is pressed, which goes back to the page under it.
 * Such as LOAD SD, when a card must go to the PC's reader; | starts a new line
 */
class AttentionScreen : public View {
public:
    AttentionScreen() : View("Attention") { }

    // Opened over the page that has the keys, or shown again in place of what it shows; with sound, a beep at each
    // flash
    void show(const char *text, bool sound);

    bool notifyCharacter(char c) override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

protected:
    void enter() override;

    void leaveView() override;

private:
    void draw(uint16_t letters, uint16_t background);

    char text[64] = {};
    bool beeping = false;
};

/*
 * Device > Web view (info/web-view.md): WiFi on while this page is open, and only then. The device is an access point;
 * the page says which network to join and its password, then, once a phone, tablet or laptop has joined, the address
 * to open in its browser, NaviView, with what has been asked and sent. Esc leaves: WiFi off, and a restart
 */
// The web view's answers worked out on the device, the file check among them, given to the server (web_api.cpp)
void web_api_routes();

// /api/check's answer for the navigation's files, captured: a line for each file, as the counts give
void test_web_file_check(self_test_t *test);

// The web view's logs and voyage (web_logs.cpp, todo 4.1 and 4.2): /api/times and /api/voyage
void web_logs_routes();

void test_watch_rate(self_test_t *test);

// The web view's planisphere (web_sky.cpp, todo 4.4): /api/sky, the bodies above the horizon and the asterisms
void web_sky_routes();

// /api/sky against the bodies above the horizon for the same situation
void test_web_sky(self_test_t *test);

/*
 * The plan edited from the web view (web_plan.cpp, todo 4.4): /api/plan, /api/bodies, /api/waypoints. Each change as
 * the device's own pages make it, false with why when it cannot be made
 */
void web_plan_routes();

// ORIGIN, DESTINATION or FIX from the waypoint file by name, without the name index, which the web view's boot lacks
position_p web_place(const char *name);
bool web_here_and_now(plan_situation_t *situation);

bool web_plan_now(const char **why);
bool web_plan_bodies_only(const char **why);
bool web_plan_then(const timepoint_t &time, plan_place_t place, uint32_t waypoint, const char **why);
bool web_plan_add(uint8_t body, const char **why);
bool web_plan_remove(uint8_t body, const char **why);
bool web_plan_clear(const char **why);

// A body toggled from the sky, as the planisphere's Enter; a question when a plan with a time and place would be
// replaced by a bodies-only one and replace is not given
typedef enum {
    WEB_TOGGLE_FAILED,
    WEB_TOGGLE_DONE,
    WEB_TOGGLE_ASKS
} web_toggle_t;

web_toggle_t web_plan_toggle(uint8_t body, bool given, bool replace, char *question, size_t size, const char **why);

// The plan's changes on the self test's plan, each read back by /api/plan
void test_web_plan(self_test_t *test);

// A date and time as the page gives them, "2026-12-27" and "18:30" or "18:30:15", hours past 24 the days after
bool web_parse_time(const char *date, const char *clock, timepoint_t *time);

/*
 * The device's state from the web view (web_state.cpp): /api/state, now, the passage's values, the settings and the own
 * variation, each set as the device's own page sets it; false with why when it cannot be
 */
void web_state_routes();
bool web_state_now(const char *date, const char *clock, const char **why);
bool web_state_set(const char *name, double value, const char **why);
bool web_state_index(double reading, const char **why);
bool web_state_choose(const char *name, const char *value, const char **why);
bool web_state_variation(const own_variation_t &given, const char **why);
bool web_state_clear(const char *name, const char **why);

// The values set as the page sets them, read back, the ranges refused, and put back
void test_web_state(self_test_t *test);

class WaypointLibrary;
class Places;
class RouteBook;
class NearbySearch;

/*
 * Origin, destination, the waypoints and the collections from the web view (web_places.cpp, todo 4.6): /api/places,
 * /api/waypoints, /api/collections, /api/charted, /api/nearby. Each change by the library, places and route book given, the
 * device's own in use, the self test's in its test; false with why when it cannot be made
 */
void web_places_routes();
bool web_place_typed(Places &where, bool origin, double latitude, double longitude, const char **why);
bool web_place_from_fix(Places &where, bool origin, const char **why);
bool web_place_from_waypoint(WaypointLibrary &library, Places &where, bool origin, uint32_t number, const char **why);
bool web_place_from_collection(Places &where, bool origin, uint8_t number, uint32_t slot, const char **why);
bool web_place_clear(Places &where, bool origin, const char **why);
bool web_waypoint_add(WaypointLibrary &library, const char *name, double latitude, double longitude,
                      waypoint_provenance_t provenance, const waypoint_description_t &description, waypoint_t *added,
                      const char **why);
bool web_waypoint_change(WaypointLibrary &library, RouteBook &book, uint32_t number, const char *name,
                         double latitude, double longitude, waypoint_t *changed, const char **why);
bool web_waypoint_delete(WaypointLibrary &library, RouteBook &book, uint32_t number, bool *kept, const char **why);
bool web_nearby(NearbySearch &search, const position_coords &around, nearby_kind_t only, int asked, int *level,
                const char **why);
void test_web_places(self_test_t *test);

// The passage's calculations and the vitals from the web view (web_calculate.cpp): /api/calculate, /api/vitals
void web_calculate_routes();
struct course_distance_t;
struct destination_t;
struct course_offset_result_t;
bool web_calculate_distance(Places &where, course_distance_t *result, const char **why);
bool web_calculate_destination(Places &where, destination_t *result, const char **why);
bool web_calculate_offset(Places &where, double nm, int side, course_offset_result_t *result, const char **why);
void test_web_calculate(self_test_t *test);

// Whether the navigator can choose a body: a star of the catalogue, or the Sun, the Moon or a planet (web_plan.cpp)
bool web_body_choosable(uint8_t body);

// A body's almanac at a time (web_almanac.cpp): degrees; right ascension in hours
typedef struct web_almanac_t {
    bool computed = false;
    double greenwichHourAngle = 0;
    double declination = 0;
    double rightAscension = 0;
    bool placed = false;            // Seen from a place: azimuth set
    bool observable = false;        // Above the horizon there: sextant altitude set
    double azimuth = 0;
    double sextantAltitude = 0;
} web_almanac_t;

/*
 * The almanac from the web view (web_almanac.cpp): /api/day, /api/almanac, /api/eclipses, /api/lunar. The day at a
 * place, of a Julian day number or, with 0, the one holding the device's time; a body at a time, from a place if one
 * is set; the eclipses after a Julian date or before it, earliest first
 */
struct day_almanac_t;
struct eclipse_t;
void web_almanac_routes();
bool web_day(const position_coords &place, uint32_t julianDay, day_almanac_t *day, uint32_t *dayNumber);
bool web_body_almanac(uint8_t body, const timepoint_t &time, const position_p &from, web_almanac_t *result);
uint32_t web_eclipses(double julianDate, bool backwards, eclipse_t *found, uint32_t most);
void test_web_almanac(self_test_t *test);

// The twilight sky from the web view (web_twilight.cpp): /api/twilight, the chart of a date's sunset or sunrise
void web_twilight_routes();
void test_web_twilight(self_test_t *test);

// The routes from the web view (web_routes.cpp, todo 4.6): /api/routes, each change by the route book given
typedef enum {
    WEB_POINT_WAYPOINT,
    WEB_POINT_POSITION,
    WEB_POINT_ORIGIN,
    WEB_POINT_DESTINATION
} web_point_kind_t;

void web_routes_routes();
bool web_route_new(RouteBook &book, const char *name, route_t *made, const char **why);
bool web_route_delete(RouteBook &book, uint32_t routeSlot, const char **why);
bool web_route_add(RouteBook &book, uint32_t routeSlot, uint32_t after, web_point_kind_t kind, uint32_t number,
                   double latitude, double longitude, const char **why);
bool web_route_remove(RouteBook &book, uint32_t pointSlot, const char **why);
bool web_route_split(RouteBook &book, uint32_t pointSlot, double longest, uint32_t *parts, const char **why);
bool web_route_follow(RouteBook &book, uint32_t routeSlot, uint32_t pointSlot, const char **why);
bool web_route_next(RouteBook &book, const char **why);
bool web_route_stop(RouteBook &book, const char **why);
void test_web_routes(self_test_t *test);

// /api/times and /api/voyage against the time log and the result log they read
void test_web_logs(self_test_t *test);

/*
 * The result log cleared from the web view by a code the device shows (web_logs.cpp, the user, 2026-12-27): asked,
 * the code given; tried once, right or wrong, within two minutes. While a code is live, the web view's screen shows
 * it, the results it would clear and the seconds left
 */
uint32_t web_results_ask();
bool web_results_clear(uint32_t code, const char **why);
bool web_clear_code_shown(uint32_t *code, uint32_t *results, uint32_t *seconds);

// The code's rules on the self test's result logs: a wrong try spends it, a right one clears every copy
void test_results_clear(self_test_t *test);

// The home network kept with the settings and read back, and /api/network's answer, the password never in it
void test_home_network(self_test_t *test);

// The deviation card's JSON (/api/deviation) against the device's curve, in the self test's compass log
void test_deviation_card(self_test_t *test);

/*
 * The web view (info/web-view.md). As the menu's entry it restarts the device into the web view's own boot
 * (web_boot_mark); in that boot it is the only page, the server on while it is shown, and Esc restarts the device as
 * it always starts
 */
class WebView : public View {
public:
    explicit WebView(const bool ownBoot = false) : View("Web view"), ownBoot(ownBoot) { }

    void service() override;

    void notifyEsc() override;

protected:
    void enter() override;

private:
    const bool ownBoot;
    bool on = false;
    uint8_t stations = 0;
    uint32_t requests = 0;
    uint32_t drawnAt = 0;
    bool codeShown = false;         // A code to clear the result log on the screen

    void draw();
};

#endif //NAVIPUTER_DEVICE_UI_H
