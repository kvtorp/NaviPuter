//
// The almanac from the web view (the user, 2026-12-28; info/web-view.md): the day at the origin, as Time > Day has it;
// a body's GHA, declination and right ascension at a time, and on each hour of its date, as Time > Almanac gives them,
// with where it stands from the origin; Jupiter's moons' eclipses, as Time > Jupiter's moons lists them; and the
// lunar plan, the pairs worth a distance now at the origin, put into the plan and taken out as Time > Lunar plan does
//
//     GET  /api/day[?date=YYYY-MM-DD]        the apparent solar day at the origin, the one holding the device's time
//                                            without a date: its events and its timeline
//     GET  /api/almanac?body=[&date=&time=]  the body at the time, the device's without one, and on each hour
//     GET  /api/eclipses[?date=&time=|?after=JD|?before=JD][&count=]
//                                            the eclipses from the time, the device's without one, or after or before
//                                            an eclipse's Julian date
//     GET  /api/lunar                        the pairs now at the origin, and the lunar plan
//     POST /api/lunar?do=add|remove&body=    a pair put into the plan or taken out
//

#include "device_ui.h"
#include <web_server.h>
#include <stars_ui.h>
#include <stars_calc.h>
#include <stars_horizon.h>
#include <day_almanac.h>
#include <eclipse_calendar.h>
#include <lunar_distance.h>
#include <ephemeris_files.h>
#include <places.h>
#include <device_clock.h>
#include <persistence.h>
#include <angles.h>
#include <geodesy.h>
#include <logging.h>
#include <self_test.h>
#include <cJSON.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <memory>

static constexpr double ALMANAC_DEGREES = 180.0 / M_PI;
// The most eclipses in one answer
static constexpr uint32_t ECLIPSES_MOST = 60;
// A tenth of a second, as a Julian date: the next eclipse is looked for from just after one
static constexpr double ECLIPSE_JUST_AFTER = 0.1 / 86400;

// A time as the page reads it: "2026-12-28", "18:30:05"
static void date_text(char *text, const size_t size, const timepoint_t &time) {
    snprintf(text, size, "%04lu-%02lu-%02lu", (unsigned long) time.year, (unsigned long) time.month,
             (unsigned long) time.day);
}

static void clock_text(char *text, const size_t size, const timepoint_t &time) {
    snprintf(text, size, "%02lu:%02lu:%02lu", (unsigned long) time.hour, (unsigned long) time.minute,
             (unsigned long) time.second);
}

// The time asked by date= and time=, the device's own without them; false for one not a time
static bool asked_time(timepoint_t *time) {
    char date[16] = {};
    char clock[16] = {};
    const bool dated = web_argument("date", date, sizeof(date));
    web_argument("time", clock, sizeof(clock));

    if (!dated) {
        *time = get_now();
        compute_julian_date(time);
        return time->year != 0;
    }

    const bool parsed = web_parse_time(date, clock[0] != '\0' ? clock : "00:00:00", time);
    compute_julian_date(time);
    return parsed;
}


// ************** The day

static const char *light_name(const sun_light_t light) {
    switch (light) {
        case SUN_ASTRONOMICAL: return "astronomical";
        case SUN_NAUTICAL: return "nautical";
        case SUN_CIVIL: return "civil";
        case SUN_DAY: return "day";
        default: return "night";
    }
}

static const char *entry_name(const day_entry_t &entry) {
    switch (entry.what) {
        case day_entry_t::MIDNIGHT: return "midnight";
        case day_entry_t::DAWN: return "dawn";
        case day_entry_t::SUNRISE: return "sunrise";
        case day_entry_t::SUN_NOON: return "noon";
        case day_entry_t::SUNSET: return "sunset";
        case day_entry_t::DUSK: return "dusk";
        case day_entry_t::MOONRISE: return "moonrise";
        case day_entry_t::MOON_NOON: return "moonNoon";
        case day_entry_t::MOONSET: return "moonset";
        default: return "light";
    }
}

/*
 * The day of the Julian day number at a place, as Time > Day computes it; or, with julianDay 0, the day that holds
 * the device's time there: the date's mean day, then the one before or after where the time falls between the mean and
 * the apparent midnight
 */
bool web_day(const position_coords &place, uint32_t julianDay, day_almanac_t *day, uint32_t *dayNumber) {
    timepoint_t now = get_now();
    compute_julian_date(&now);
    const bool fromNow = julianDay == 0;
    julianDay = fromNow ? (uint32_t) floor(now.julianDate + 0.5 + place.longitude / 360) : julianDay;

    for (int pass = 0; pass < 2; pass++) {
        uint32_t year = 0;
        uint32_t month = 0;
        uint32_t date = 0;
        calendar_date_of(julianDay, &year, &month, &date);

        if (!compute_day_almanac(year, month, date, place, Persistence.getHeightOfEye(), day)) {
            LOG_ERROR("ER2048", "Web: the day's almanac could not be computed");
            return false;
        }

        const int step = !fromNow || pass > 0 ? 0 : now.julianDate < day->start ? -1 : now.julianDate >= day->end ? 1 : 0;

        if (step == 0) {
            break;
        }

        julianDay += step;
    }

    *dayNumber = julianDay;
    return true;
}

static void reply_event(const char *name, const day_event_t &event, const bool last) {
    const char *state = event.state == day_event_t::FOUND ? "found" : event.state == day_event_t::ABOVE ? "above"
                      : event.state == day_event_t::BELOW ? "below" : "none";
    const timepoint_t time = time_at(event.julianDate);
    char date[16];
    char clock[16];
    char altitude[24] = "null";
    char line[220];
    date_text(date, sizeof(date), time);
    clock_text(clock, sizeof(clock), time);

    if (!isnan(event.altitude)) {
        snprintf(altitude, sizeof(altitude), "%.5f", event.altitude * ALMANAC_DEGREES);
    }

    snprintf(line, sizeof(line), "\"%s\":{\"state\":\"%s\",\"julianDate\":%.6f,\"date\":\"%s\",\"time\":\"%s\","
             "\"azimuth\":%.2f,\"altitude\":%s}%s", name, state, event.julianDate, date, clock,
             fmod(event.azimuth * ALMANAC_DEGREES + 360, 360), altitude, last ? "" : ",");
    web_reply(line);
}

// /api/day: the events of the day at the origin, and its timeline
static void send_day() {
    const position_p origin = places.origin();
    char asked[16] = {};
    unsigned long year = 0;
    unsigned long month = 0;
    unsigned long date = 0;

    if (origin.provenance == NOT_SET) {
        web_reply_error(409, "No origin set: the day is computed for the origin");
        return;
    }

    const bool dated = web_argument("date", asked, sizeof(asked));

    if (dated && (sscanf(asked, "%lu-%lu-%lu", &year, &month, &date) != 3 || year < 1900 || year > 2200 ||
                  month < 1 || month > 12 || date < 1 || date > 31)) {
        web_reply_error(400, "date= as 2026-12-28");
        return;
    }

    if (!dated && get_now().year == 0) {
        web_reply_error(409, "The device's time is not set: set it in State");
        return;
    }

    day_almanac_t day;
    uint32_t dayNumber = 0;

    if (!web_day(origin.position, dated ? julian_day_number(year, month, date) : 0, &day, &dayNumber)) {
        web_reply_error(409, "The day could not be computed: the ephemeris does not hold it");
        return;
    }

    uint32_t y = 0;
    uint32_t m = 0;
    uint32_t d = 0;
    calendar_date_of(dayNumber, &y, &m, &d);
    char line[300];
    snprintf(line, sizeof(line), "{\"date\":\"%04lu-%02lu-%02lu\",\"latitude\":%.6f,\"longitude\":%.6f,"
             "\"heightOfEye\":%.2f,\"start\":%.6f,\"end\":%.6f,\"lightAtStart\":\"%s\",\"moonUpAtStart\":%s,"
             "\"moonLit\":%.4f,\"moonWaxing\":%s,\"events\":{", (unsigned long) y, (unsigned long) m,
             (unsigned long) d, origin.position.latitude, origin.position.longitude, Persistence.getHeightOfEye(),
             day.start, day.end, light_name(day.lightAtStart), day.moonUpAtStart ? "true" : "false", day.moonLit,
             day.moonWaxing ? "true" : "false");
    web_reply_begin("application/json");
    web_reply(line);
    reply_event("sunrise", day.sunRise, false);
    reply_event("noon", day.sunNoon, false);
    reply_event("sunset", day.sunSet, false);
    reply_event("civilDawn", day.dawn[0], false);
    reply_event("nauticalDawn", day.dawn[1], false);
    reply_event("astronomicalDawn", day.dawn[2], false);
    reply_event("civilDusk", day.dusk[0], false);
    reply_event("nauticalDusk", day.dusk[1], false);
    reply_event("astronomicalDusk", day.dusk[2], false);
    reply_event("moonrise", day.moonRise, false);
    reply_event("moonNoon", day.moonNoon, false);
    reply_event("moonset", day.moonSet, true);
    web_reply("},\"timeline\":[");

    day_entry_t entries[DAY_ENTRIES];
    const uint8_t count = day_calendar(day, entries);

    for (uint8_t n = 0; n < count; n++) {
        const timepoint_t time = time_at(entries[n].julianDate);
        char clock[16];
        clock_text(clock, sizeof(clock), time);
        snprintf(line, sizeof(line), "%s{\"what\":\"%s\",\"julianDate\":%.6f,\"time\":\"%s\",\"light\":\"%s\","
                 "\"moonUp\":%s}", n == 0 ? "" : ",", entry_name(entries[n]), entries[n].julianDate, clock,
                 light_name(entries[n].light), entries[n].moonUp ? "true" : "false");
        web_reply(line);
    }

    web_reply("]}");
    web_reply_end();
}


// ************** A body's almanac

/*
 * A body at a time, as Time > Almanac computes it: its GHA, declination and right ascension of date; and from a place,
 * if one is given, its azimuth and sextant altitude for the height of eye, where it can be seen. False if it could not
 * be computed
 */
bool web_body_almanac(const uint8_t body, const timepoint_t &time, const position_p &from, web_almanac_t *result) {
    *result = web_almanac_t();
    almanac_t almanac;
    step0_set_time_body(&almanac, time, body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state != almanac_t::COMPLETE) {
        return false;
    }

    right_ascension_declination(almanac.step10.directionOfDate, &result->rightAscension, &result->declination);
    const Vector3D &ground = almanac.step11.groundLocation;
    const double greenwich = -atan2(ground.y, ground.x) * ALMANAC_DEGREES;
    result->greenwichHourAngle = greenwich < 0 ? greenwich + 360 : greenwich;
    result->computed = true;

    horizon_position_t horizon;
    result->placed = from.provenance != NOT_SET &&
                     compute_horizon_position(&almanac, from.position.location, Persistence.getHeightOfEye(), &horizon);
    result->observable = result->placed && horizon.observable;
    result->azimuth = result->placed ? horizon.azimuth * ALMANAC_DEGREES : 0;
    result->sextantAltitude = result->observable ? horizon.sextantAltitude * ALMANAC_DEGREES : 0;
    return true;
}

// /api/almanac: the body at the time, from the origin where it is set, and on each hour of the date
static void send_almanac() {
    char bodyText[8] = {};
    timepoint_t time;
    web_argument("body", bodyText, sizeof(bodyText));
    char *end = nullptr;
    const unsigned long number = strtoul(bodyText, &end, 10);

    if (end == bodyText || number > 255 || !web_body_choosable((uint8_t) number)) {
        web_reply_error(400, "body= a body's number, as /api/bodies lists them");
        return;
    }

    if (!asked_time(&time)) {
        web_reply_error(409, "Not a time, or the device's time is not set");
        return;
    }

    const uint8_t body = (uint8_t) number;
    const position_p origin = places.origin();
    web_almanac_t at;

    if (!web_body_almanac(body, time, origin, &at)) {
        LOG_ERROR("ER2049", "Web: the almanac of body %u could not be computed", (unsigned) body);
        web_reply_error(409, "Not computed: the time is outside the ephemeris");
        return;
    }

    char name[FILE_STRING_LENGTH + 1];
    char date[16];
    char clock[16];
    char gha[24];
    char declination[24];
    char rightAscension[24];
    char line[400];
    strncpy(name, starNames.getName(body).buffer, sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    date_text(date, sizeof(date), time);
    clock_text(clock, sizeof(clock), time);
    format_dm(gha, sizeof(gha), at.greenwichHourAngle);
    format_dm(declination, sizeof(declination), fabs(at.declination));
    format_hm(rightAscension, sizeof(rightAscension), at.rightAscension);
    snprintf(line, sizeof(line), "{\"body\":%u,\"name\":\"%s\",\"date\":\"%s\",\"time\":\"%s\",\"gha\":%.6f,"
             "\"ghaText\":\"%s\",\"declination\":%.6f,\"declinationText\":\"%s %c\",\"rightAscension\":%.6f,"
             "\"rightAscensionText\":\"%s\",\"placed\":%s,\"observable\":%s,\"azimuth\":%.3f,\"sextantAltitude\":%.5f,"
             "\"heightOfEye\":%.2f,\"hours\":[", (unsigned) body, name, date, clock, at.greenwichHourAngle, gha,
             at.declination, declination, at.declination < 0 ? 'S' : 'N', at.rightAscension, rightAscension,
             at.placed ? "true" : "false", at.observable ? "true" : "false", at.azimuth, at.sextantAltitude,
             Persistence.getHeightOfEye());
    web_reply_begin("application/json");
    web_reply(line);

    // Each hour of the date, as an almanac's page tables them: GHA and declination, to interpolate between
    for (uint32_t hour = 0; hour < 24; hour++) {
        timepoint_t onTheHour = time;
        onTheHour.hour = hour;
        onTheHour.minute = 0;
        onTheHour.second = 0;
        compute_julian_date(&onTheHour);
        web_almanac_t hourly;
        const bool computed = web_body_almanac(body, onTheHour, position_p(), &hourly);
        format_dm(gha, sizeof(gha), hourly.greenwichHourAngle);
        format_dm(declination, sizeof(declination), fabs(hourly.declination));
        snprintf(line, sizeof(line), "%s{\"hour\":%lu,\"computed\":%s,\"gha\":%.6f,\"ghaText\":\"%s\","
                 "\"declination\":%.6f,\"declinationText\":\"%s %c\"}", hour == 0 ? "" : ",", (unsigned long) hour,
                 computed ? "true" : "false", hourly.greenwichHourAngle, gha, hourly.declination, declination,
                 hourly.declination < 0 ? 'S' : 'N');
        web_reply(line);
    }

    web_reply("]}");
    web_reply_end();
}


// ************** Jupiter's moons

// The places of a map, east to west, four either side of the planet: '.' a moon, 'X' the one eclipsed
static void eclipse_map(char *text, const eclipse_t &eclipse) {
    const uint8_t lit = eclipse.before | eclipse.after;
    const uint8_t changed = eclipse.before ^ eclipse.after;

    for (uint8_t place = 0; place < 2 * ECLIPSE_MAP_SIDE; place++) {
        const uint8_t bit = 0x80 >> place;
        text[place] = (changed & bit) != 0 ? 'X' : (lit & bit) != 0 ? '.' : ' ';
    }

    text[2 * ECLIPSE_MAP_SIDE] = '\0';
}

/*
 * Eclipses into found, at most most: after a Julian date, or, backwards, the ones before it, earliest first. The
 * number found
 */
uint32_t web_eclipses(const double julianDate, const bool backwards, eclipse_t *found, const uint32_t most) {
    uint32_t count = 0;
    eclipseCalendar.begin();

    for (bool more = most > 0; more; ) {
        const double from = count == 0 ? julianDate : found[count - 1].julianDate + (backwards ? -ECLIPSE_JUST_AFTER
                                                                                               : ECLIPSE_JUST_AFTER);
        more = backwards ? eclipseCalendar.previous(from, &found[count]) : eclipseCalendar.next(from, &found[count]);
        count += more ? 1 : 0;
        more = more && count < most;
    }

    eclipseCalendar.end();

    for (uint32_t n = 0; backwards && n < count / 2; n++) {
        const eclipse_t swap = found[n];
        found[n] = found[count - 1 - n];
        found[count - 1 - n] = swap;
    }

    return count;
}

static void send_eclipses() {
    char text[24] = {};
    uint32_t most = 20;
    timepoint_t time;
    double julianDate = 0;
    bool backwards = false;

    if (web_argument("count", text, sizeof(text))) {
        const unsigned long asked = strtoul(text, nullptr, 10);
        most = asked < 1 ? 1 : asked > ECLIPSES_MOST ? ECLIPSES_MOST : (uint32_t) asked;
    }

    if (web_argument("after", text, sizeof(text))) {
        julianDate = strtod(text, nullptr) + ECLIPSE_JUST_AFTER;
    } else if (web_argument("before", text, sizeof(text))) {
        julianDate = strtod(text, nullptr) - ECLIPSE_JUST_AFTER;
        backwards = true;
    } else if (asked_time(&time)) {
        julianDate = time.julianDate;
    } else {
        web_reply_error(409, "Not a time, or the device's time is not set");
        return;
    }

    std::unique_ptr<eclipse_t[]> found(new (std::nothrow) eclipse_t[most]);

    if (!found) {
        LOG_ERROR("ER2050", "Web: no memory for the eclipses");
        web_reply_error(503, "No memory for the eclipses");
        return;
    }

    const uint32_t count = web_eclipses(julianDate, backwards, found.get(), most);
    web_reply_begin("application/json");
    web_reply("[");
    char line[220];

    for (uint32_t n = 0; n < count; n++) {
        const eclipse_t &eclipse = found[n];
        char date[16];
        char clock[16];
        char map[2 * ECLIPSE_MAP_SIDE + 1];
        date_text(date, sizeof(date), eclipse.time);
        clock_text(clock, sizeof(clock), eclipse.time);
        eclipse_map(map, eclipse);
        snprintf(line, sizeof(line), "%s{\"julianDate\":%.7f,\"date\":\"%s\",\"time\":\"%s\",\"moon\":\"%s\","
                 "\"reappears\":%s,\"east\":\"%.4s\",\"west\":\"%.4s\"}", n == 0 ? "" : ",", eclipse.julianDate, date,
                 clock, jupiter_moon_name(eclipse.moon), eclipse.reappears ? "true" : "false", map,
                 map + ECLIPSE_MAP_SIDE);
        web_reply(line);
    }

    web_reply("]");
    web_reply_end();
}


// ************** The lunar plan

static void reply_pair(const lunar_pair_t &pair, const bool planned, const bool first) {
    char name[FILE_STRING_LENGTH + 1];
    char line[300];
    strncpy(name, starNames.getName(pair.body).buffer, sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    const double worth = lunar_tenth_worth(pair.rate);
    snprintf(line, sizeof(line), "%s{\"body\":%u,\"name\":\"%s\",\"distance\":%.4f,\"farLimb\":%s,"
             "\"moonAltitude\":%.2f,\"bodyAltitude\":%.2f,\"tenthSeconds\":%.1f,\"clock\":%.1f,\"hour\":%u,"
             "\"planned\":%s}", first ? "" : ",",
             (unsigned) pair.body, name, pair.at.distance * ALMANAC_DEGREES, pair.at.farLimb ? "true" : "false",
             pair.at.moonAltitude * ALMANAC_DEGREES, pair.at.bodyAltitude * ALMANAC_DEGREES,
             isfinite(worth) ? worth : -1.0, pair.at.clock * ALMANAC_DEGREES, (unsigned) clock_hour(pair.at.clock),
             planned ? "true" : "false");
    web_reply(line);
}

// The pairs now at the origin, as Time > Lunar plan lists them; the number, 0 with why where there are none
static uint32_t lunar_pairs_now(plan_situation_t *situation, lunar_pair_t *pairs, const char **why) {
    if (!situation_here_and_now(situation)) {
        *why = "No origin set";
        return 0;
    }

    if (situation->time.year == 0) {
        *why = "The device's time is not set: set it in State";
        return 0;
    }

    timepoint_t now = situation->time;
    compute_julian_date(&now);
    const uint32_t count = list_lunar_pairs(now.julianDate, situation->position, pairs, LUNAR_PAIR_CAPACITY);
    *why = count == 0 ? "No good pair now: the Moon not up, or no body placed well beside it" : "";
    return count;
}

static void send_lunar_state(const plan_situation_t &situation, const lunar_pair_t *pairs, const uint32_t count,
                             const char *why) {
    const uint32_t marks = lunar_plan_marks(situation, pairs, count);
    char date[16] = "";
    char clock[16] = "";
    char line[260];
    date_text(date, sizeof(date), situation.time);
    clock_text(clock, sizeof(clock), situation.time);
    snprintf(line, sizeof(line), "{\"date\":\"%s\",\"time\":\"%s\",\"latitude\":%.6f,\"longitude\":%.6f,"
             "\"why\":\"%s\",\"pairs\":[", date, clock, situation.position.latitude, situation.position.longitude, why);
    web_reply_begin("application/json");
    web_reply(line);

    for (uint32_t n = 0; n < count; n++) {
        reply_pair(pairs[n], (marks >> n & 1) != 0, n == 0);
    }

    // The plan as it is: its time and place, and its pairs as they were found when put in
    const bool opened = lunarPlan.begin();
    const plan_situation_t &plan = lunarPlan.situation();
    const uint32_t planned = opened ? lunarPlan.count() : 0;
    date_text(date, sizeof(date), plan.time);
    clock_text(clock, sizeof(clock), plan.time);
    snprintf(line, sizeof(line), "],\"plan\":{\"exists\":%s,\"date\":\"%s\",\"time\":\"%s\",\"latitude\":%.6f,"
             "\"longitude\":%.6f,\"pairs\":[", opened ? "true" : "false", date, clock, plan.position.latitude,
             plan.position.longitude);
    web_reply(line);
    bool first = true;

    for (uint32_t n = 0; n < planned; n++) {
        lunar_pair_t pair;

        if (lunarPlan.get(n, &pair)) {
            reply_pair(pair, true, first);
            first = false;
        }
    }

    lunarPlan.end();
    web_reply("]}}");
    web_reply_end();
}

// /api/lunar: GET the pairs and the plan; POST a pair put in or taken out, answered with them as they then are
static void send_lunar() {
    std::unique_ptr<lunar_pair_t[]> pairs(new (std::nothrow) lunar_pair_t[LUNAR_PAIR_CAPACITY]);

    if (!pairs) {
        LOG_ERROR("ER2051", "Web: no memory for the lunar pairs");
        web_reply_error(503, "No memory for the pairs");
        return;
    }

    plan_situation_t situation;
    const char *why = "";
    const uint32_t count = lunar_pairs_now(&situation, pairs.get(), &why);

    if (!situation.known || situation.time.year == 0) {
        web_reply_error(409, why);
        return;
    }

    if (!web_posted()) {
        send_lunar_state(situation, pairs.get(), count, why);
        return;
    }

    char what[8] = {};
    char bodyText[8] = {};
    web_argument("do", what, sizeof(what));
    web_argument("body", bodyText, sizeof(bodyText));
    const unsigned long body = strtoul(bodyText, nullptr, 10);
    const bool adding = strcmp(what, "add") == 0;
    const uint32_t marks = lunar_plan_marks(situation, pairs.get(), count);
    uint32_t found = count;

    for (uint32_t n = 0; n < count; n++) {
        found = pairs[n].body == body ? n : found;
    }

    if (!adding && strcmp(what, "remove") != 0) {
        web_reply_error(400, "do= is add or remove");
        return;
    }

    if (found == count) {
        web_reply_error(409, "Not a pair worth a distance now");
        return;
    }

    const bool inPlan = (marks >> found & 1) != 0;

    if (adding != inPlan && !lunar_plan_change(situation, pairs[found], inPlan)) {
        web_reply_error(409, "The plan could not be written");
        return;
    }

    LOG_STATUS("Web: lunar plan, body %lu %s", body, adding ? "put in" : "taken out");
    send_lunar_state(situation, pairs.get(), count, why);
}

void web_almanac_routes() {
    web_route("/api/day", send_day);
    web_route("/api/almanac", send_almanac);
    web_route("/api/eclipses", send_eclipses);
    web_route("/api/lunar", send_lunar);
}


// ************** The self test

/*
 * The day at a place against the device's own day almanac, a body's almanac against the sky's own computation, and
 * the eclipses after and before a date, in order and back again
 */
void test_web_almanac(self_test_t *test) {
    // The day of 2026-06-21 at Palma: the Sun up from about 04:15 to 19:20 UTC, noon about 11:48, the nights short
    const position_coords palma = position_at_lat_lon(39.55, 2.63);
    day_almanac_t day;
    uint32_t number = 0;
    const bool dayFound = web_day(palma, julian_day_number(2026, 6, 21), &day, &number);
    check_true(test, "web almanac: the day of 2026-06-21 at Palma", dayFound && number ==
                                                                   julian_day_number(2026, 6, 21));
    check_true(test, "web almanac: the Sun rises and sets, noon between",
               dayFound && day.sunRise.state == day_event_t::FOUND && day.sunSet.state == day_event_t::FOUND &&
               day.sunRise.julianDate < day.sunNoon.julianDate && day.sunNoon.julianDate < day.sunSet.julianDate);
    check_near(test, "web almanac: noon, hours UTC", fmod(day.sunNoon.julianDate + 0.5, 1) * 24, 11.85, 0.1, " h");
    check_near(test, "web almanac: the day's length", (day.sunSet.julianDate - day.sunRise.julianDate) * 24, 15.0,
               0.25, " h");

    // The Sun at noon of the summer solstice: its declination at its highest, its GHA near 0 at 12h UTC
    timepoint_t noon;
    noon.year = 2026;
    noon.month = 6;
    noon.day = 21;
    noon.hour = 12;
    compute_julian_date(&noon);
    web_almanac_t sun;
    const bool sunComputed = web_body_almanac(SOLAR_SUN, noon, position_p(), &sun);
    check_true(test, "web almanac: the Sun computed", sunComputed && !sun.placed);
    check_near(test, "web almanac: the Sun's declination at the solstice", sun.declination, 23.44, 0.02, "°");
    check_angle(test, "web almanac: the Sun's GHA at 12h, the equation of time", sun.greenwichHourAngle, 359.6, 0.3);

    eclipse_t after[4];
    eclipse_t before[4];
    const uint32_t onward = web_eclipses(noon.julianDate, false, after, 4);
    check_true(test, "web almanac: eclipses after the date, in order",
               onward == 4 && after[0].julianDate >= noon.julianDate && after[1].julianDate > after[0].julianDate &&
               after[3].julianDate > after[2].julianDate);
    const uint32_t back = onward == 4 ? web_eclipses(after[3].julianDate - ECLIPSE_JUST_AFTER, true, before, 3) : 0;
    check_true(test, "web almanac: the ones before the last, earliest first, the same",
               back == 3 && before[0].julianDate == after[0].julianDate && before[2].julianDate == after[2].julianDate);
}
