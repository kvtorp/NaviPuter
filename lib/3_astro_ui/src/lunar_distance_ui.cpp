#include "stars_ui.h"
#include <angles.h>
#include <calendar.h>
#include <device_clock.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <persistence.h>
#include <places.h>
#include <result_log.h>
#include <stars_calc.h>
#include <waypoints_ui.h>
#include <math.h>
#include <string.h>

// Find, for the lunar distance's place: the waypoint is taken back to the wizard
static FindWaypoint lunarWaypointFinder("Waypoint", FIND_CHOOSE);

static const char *const PLACE_CHOICES[] = { "Origin", "Destination", "Fix", "A waypoint" };
static constexpr uint32_t WAYPOINT_CHOICE = 3;

static constexpr double DAY_SECONDS = 86400;

// A tenth of a minute of arc, radians: what a sextant reads to
static constexpr double TENTH_OF_A_MINUTE = 0.1 / 60 * M_PI / 180;

static constexpr double ARCMINUTES_AN_HOUR = 180 / M_PI * 60 * 3600;

static_assert(LUNAR_PAIR_CAPACITY <= 32, "the pairs in the plan are the bits of a word");

// Under the time and the heading, a pair a line
static constexpr uint32_t PAIR_WINDOW = SCREEN_LINES - 2;

static const char *limb_text(const bool farLimb) {
    return farLimb ? "Far limb" : "Near limb";
}

double lunar_tenth_worth(const double rate) {
    return fabs(rate) > 0 ? TENTH_OF_A_MINUTE / fabs(rate) : INFINITY;
}

static void print_time_of_day(const char *label, const double julianDate) {
    const timepoint_t time = time_at(julianDate);

    screen.printf("%s %02lu:%02lu:%02lu UTC\n", label, (unsigned long) time.hour, (unsigned long) time.minute,
                  (unsigned long) time.second);
}

static const char *place_label(const plan_place_t place) {
    return place == PLAN_PLACE_ORIGIN ? ORIGIN_WAYPOINT :
           place == PLAN_PLACE_DESTINATION ? DESTINATION_WAYPOINT :
           place == PLAN_PLACE_FIX ? FIX_WAYPOINT : "";
}


// ************** The wizard

// At the origin when there is one, as the navigator mostly is; the place asked only without it
void LunarDistanceWizard::enter() {
    stepText[0] = '\0';
    timeInput.skippable = false;
    distanceInput.skippable = false;

    if (placeFrom(0)) {
        askBody();
        return;
    }

    askPlace();
}

void LunarDistanceWizard::askPlace() {
    state = PLACE_ASKED;
    placeInput.question = "Lunar distance from";
    placeInput.choices = PLACE_CHOICES;
    placeInput.count = sizeof(PLACE_CHOICES) / sizeof(PLACE_CHOICES[0]);
    placeInput.open(this);
}

bool LunarDistanceWizard::placeFrom(const uint32_t chosen) {
    static const plan_place_t SOURCES[] = { PLAN_PLACE_ORIGIN, PLAN_PLACE_DESTINATION, PLAN_PLACE_FIX };
    const position_p place = chosen == 0 ? places.origin() : chosen == 1 ? places.destination() : places.fix();

    if (place.provenance == NOT_SET) {
        return false;
    }

    position = place.position;
    placeSource = SOURCES[chosen];
    strncpy(placeName, place_label(placeSource), FILE_STRING_LENGTH);
    placeName[FILE_STRING_LENGTH] = '\0';
    return true;
}

void LunarDistanceWizard::askBody() {
    state = BODY_ASKED;
    bodyInput.showUntilTyped("Lunar distance to\nthe Moon from a star,\na planet or the Sun");
    bodyInput.open(this);
}

void LunarDistanceWizard::bodyTaken(const uint8_t taken) {
    if (taken == SOLAR_MOON) {
        screen.message.show(this, "The Moon to itself:\nchoose another body");
        state = BODY_AGAIN;
        return;
    }

    body = taken;
    askTime();
}

void LunarDistanceWizard::askTime() {
    state = TIME_ASKED;
    timepoint_t now = get_now();
    compute_julian_date(&now);
    lunar_distance_t predicted;
    const bool placed = lunar_distance_at(body, now.julianDate, position.location, LUNAR_LIMB_BRIGHT, &predicted);

    // Where to turn the sextant to find the body, the Moon held in view, in place of the place when both are up now
    if (placed) {
        snprintf(timeText, sizeof(timeText), "%sMoon - %s\n%u o'clock%s", stepText, starNames.getName(body).buffer,
                 (unsigned) clock_hour(predicted.clock), timeInput.skippable ? ", X skips" : "");
    } else {
        snprintf(timeText, sizeof(timeText), "%sMoon - %s\nat %s%s", stepText, starNames.getName(body).buffer,
                 placeName, timeInput.skippable ? ", X skips" : "");
    }

    timeInput.reference = now;
    timeInput.context = timeText;
    timeInput.open(this);
}

/*
 * The watch's time on the device clock's date, past midnight UTC the next, and the device's Now set to it, as a
 * sight's is; the limb to measure to and the distance expected above the distance asked
 */
void LunarDistanceWizard::askDistance() {
    bool nextDay = false;
    watchTime = time_of_day_after(get_now(), timeInput.hour(), timeInput.minute(), timeInput.second(), &nextDay);

    watchTime.day += timeInput.days();
    normalise_date(&watchTime.year, &watchTime.month, &watchTime.day);
    set_now(watchTime);
    compute_julian_date(&watchTime);
    watch = watchTime.julianDate;

    lunar_distance_t predicted;
    const bool placed = lunar_distance_at(body, watch, position.location, LUNAR_LIMB_BRIGHT, &predicted);

    if (!placed) {
        snprintf(failureText, sizeof(failureText), "Moon or %s\nnot up, above 5°,\nor outside the data",
                 starNames.getName(body).buffer);
        state = SOLVED;
        screen.message.show(this, failureText);
        return;
    }

    char around[24];
    format_dm(around, sizeof(around), rad2deg(predicted.distance));
    // Where the body is from the Moon, unless the contact is near a horn, which matters more
    char where[16];
    snprintf(where, sizeof(where), "%u o'clock", (unsigned) clock_hour(predicted.clock));
    snprintf(distanceText, sizeof(distanceText), "%sMoon - %s\n%s, %s\n%02lu:%02lu:%02lu, about %s", stepText,
             starNames.getName(body).buffer, limb_text(predicted.farLimb),
             predicted.hornMargin < LUNAR_PAIR_HORN_MARGIN ? "near a horn" : where, (unsigned long) watchTime.hour,
             (unsigned long) watchTime.minute, (unsigned long) watchTime.second, around);

    state = DISTANCE_ASKED;
    distanceInput.label = "Sextant distance";
    distanceInput.context = distanceText;
    distanceInput.open(this);
}

// The reading with the index correction added; written to the time log, found or not
void LunarDistanceWizard::solve() {
    const double reading = distanceInput.altitude;
    const double correction = Persistence.getIndexCorrection();
    const bool solved = lunar_time(body, reading + correction, watch, position, &timeView.found);

    state = SOLVED;
    logSight(timeView.found, reading);

    if (!solved) {
        const uint8_t outcome = timeView.found.outcome;
        snprintf(failureText, sizeof(failureText), "No time found\n%s",
                 outcome == lunar_time_t::TOO_SLOW ? "The distance changes\ntoo slowly: a body\nnearer the Moon's path" :
                 outcome == lunar_time_t::NOT_FOUND ? "Not within 6 h of\nthe watch: check the\ndistance" :
                 outcome == lunar_time_t::SAME_BODY ? "The Moon to itself" :
                 "A body not up, or\noutside the data");
        screen.message.show(this, failureText);
        return;
    }

    timeView.body = body;
    timeView.watch = watch;
    timeView.reading = reading;
    timeView.indexCorrection = correction;
    timeView.open(this);
}

// Written only: a log the web view is to read, for the watch's rate over days
void LunarDistanceWizard::logSight(const lunar_time_t &found, const double measured) {
    time_entry_t entry;
    entry.method = TIME_METHOD_LUNAR_DISTANCE;
    entry.body = body;
    entry.watch = watchTime;
    entry.measured = measured;
    entry.indexCorrection = Persistence.getIndexCorrection();
    entry.placeSource = placeSource;
    strncpy(entry.placeName.buffer, placeName, FILE_STRING_LENGTH);
    entry.latitude = position.latitude;
    entry.longitude = position.longitude;
    entry.outcome = found.outcome;
    entry.found = found.outcome == lunar_time_t::FOUND ? time_at(found.julianDate) : timepoint_t();
    entry.farLimb = found.at.farLimb;
    entry.rate = found.rate;
    entry.positionSeconds = found.positionSeconds;

    const bool logged = log_time_sight(entry);

    if (!logged) {
        LOG_ERROR("ER0561", "Lunar distance: not written to the time log");
    }
}

void LunarDistanceWizard::solvedDone() {
    leave();
}

void LunarDistanceWizard::skipped() {
    leave();
}

// Esc at any step goes back to the menu; X, where the inputs take it, skips the pair
void LunarDistanceWizard::resume() {
    switch (state) {
        case PLACE_ASKED:
            if (!placeInput.set) {
                leave();
                return;
            }

            if (placeInput.chosen == WAYPOINT_CHOICE) {
                state = WAYPOINT_ASKED;
                lunarWaypointFinder.open(this);
                return;
            }

            if (!placeFrom(placeInput.chosen)) {
                state = PLACE_AGAIN;
                screen.message.show(this, "Not set\nChoose another place");
                return;
            }

            askBody();
            return;

        case PLACE_AGAIN:
            askPlace();
            return;

        case BODY_AGAIN:
            askBody();
            return;

        case WAYPOINT_ASKED:
            if (!lunarWaypointFinder.set) {
                leave();
                return;
            }

            position = lunarWaypointFinder.choice().position;
            placeSource = PLAN_PLACE_WAYPOINT;
            strncpy(placeName, lunarWaypointFinder.choice().name.buffer, FILE_STRING_LENGTH);
            placeName[FILE_STRING_LENGTH] = '\0';
            askBody();
            return;

        case BODY_ASKED:
            if (!bodyInput.set) {
                leave();
                return;
            }

            bodyTaken(bodyInput.body);
            return;

        case TIME_ASKED:
            if (timeInput.skipped) {
                skipped();
                return;
            }

            if (!timeInput.set) {
                leave();
                return;
            }

            askDistance();
            return;

        case DISTANCE_ASKED:
            if (distanceInput.skipped) {
                skipped();
                return;
            }

            if (!distanceInput.set) {
                leave();
                return;
            }

            solve();
            return;

        case SOLVED:
            solvedDone();
            return;
    }
}


// ************** Execute

void LunarExecute::enter() {
    next = 0;
    stepText[0] = '\0';

    const bool opened = lunarPlan.begin();
    count = opened ? lunarPlan.count() : 0;
    const plan_situation_t situation = opened ? lunarPlan.situation() : plan_situation_t();
    lunarPlan.end();

    if (!opened) {
        screen.message.show(parent, "No lunar plan\nMake one in\nLunar plan");
        return;
    }

    if (count == 0) {
        screen.message.show(parent, "The lunar plan\nhas no pairs");
        return;
    }

    // The plan's place: where its pairs were found
    position = situation.position;
    placeSource = situation.place;
    strncpy(placeName, situation.placeName.buffer, FILE_STRING_LENGTH);
    placeName[FILE_STRING_LENGTH] = '\0';
    timeInput.skippable = true;
    distanceInput.skippable = true;
    askBody();
}

// The next pair that can be read; after the last, the menu. The step line: its place in the plan, limb and distance
void LunarExecute::askBody() {
    lunar_pair_t pair;
    bool read = false;
    const bool opened = lunarPlan.begin();

    while (opened && next < count && !read) {
        read = lunarPlan.get(next, &pair);
        next++;
    }

    lunarPlan.end();

    if (!read) {
        LOG_STATUS("Lunar plan executed");
        screen.message.show(parent, opened ? "Lunar plan done" : "Lunar plan could\nnot be read");
        return;
    }

    snprintf(stepText, sizeof(stepText), "%lu/%lu ", (unsigned long) next, (unsigned long) count);
    bodyTaken(pair.body);
}

void LunarExecute::solvedDone() {
    askBody();
}

void LunarExecute::skipped() {
    askBody();
}


// ************** The time found

void LunarTimeView::enter() {
    almanacShown = false;
    nowSet = false;
    draw();
}

bool LunarTimeView::notifyCharacter(const char c) {
    const int32_t step = arrow_step(c);

    if (step != 0) {
        almanacShown = step > 0;
        draw();
    }

    return false;
}

// The device's Now to the time found, as the sight was taken: the watch stays the navigator's to set
void LunarTimeView::notifyEnter() {
    const timepoint_t time = time_at(found.julianDate);
    set_now(time);
    nowSet = true;
    LOG_STATUS("Device time set from a lunar distance: %04lu-%02lu-%02lu %02lu:%02lu:%02lu",
               (unsigned long) time.year, (unsigned long) time.month, (unsigned long) time.day,
               (unsigned long) time.hour, (unsigned long) time.minute, (unsigned long) time.second);
    draw();
}

void LunarTimeView::draw() {
    screen.clearScreen();

    if (almanacShown) {
        drawAlmanac();
    } else {
        drawTime();
    }

    screen.update();
}

// The time, the watch's error, and what the time is worth
void LunarTimeView::drawTime() {
    const double error = (found.julianDate - watch) * DAY_SECONDS;
    const double seconds = fabs(error);

    screen.printf("Moon - %s\n", starNames.getName(body).buffer);
    print_time_of_day("Time", found.julianDate);
    screen.printf("Watch %s %.0fm %02.0fs\n", error >= 0 ? "slow" : "fast", floor(seconds / 60),
                  fmod(seconds, 60));
    screen.printf("0.1' %.0f s, 10 nm %.0f s\n", lunar_tenth_worth(found.rate), found.positionSeconds);
    screen.printf("%s, %.1f'/h\n", limb_text(found.at.farLimb), fabs(found.rate) * ARCMINUTES_AN_HOUR);
    screen.print(nowSet ? "Now set to it\n. almanac" : "Enter sets Now to it\n. almanac");
}

// The GHA and declination of a body at a time, as the almanac gives them; false if it could not be computed
static bool greenwich_place(const uint8_t body, const double julianDate, double *gha, double *declination) {
    almanac_t almanac;
    step0_set_time_body(&almanac, time_at(julianDate), body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0559", "Lunar time: no almanac of body %u", (unsigned) body);
        return false;
    }

    double hours = 0;
    right_ascension_declination(almanac.step10.directionOfDate, &hours, declination);

    // Westward from Greenwich to the body's ground point
    const Vector3D &ground = almanac.step11.groundLocation;
    const double westward = rad2deg(-atan2(ground.y, ground.x));
    *gha = westward < 0 ? westward + 360 : westward;
    return true;
}

static void print_greenwich_place(const uint8_t body, const double julianDate) {
    double gha = 0;
    double declination = 0;
    char hourAngle[24];
    char dec[24];

    if (!greenwich_place(body, julianDate, &gha, &declination)) {
        screen.printf("%.8s: no almanac\n\n", starNames.getName(body).buffer);
        return;
    }

    format_dm(hourAngle, sizeof(hourAngle), gha);
    format_dm(dec, sizeof(dec), fabs(declination));
    screen.printf("%-8.8s GHA %s\n", starNames.getName(body).buffer, hourAngle);
    screen.printf("%-8s Dec %s %c\n", "", dec, declination < 0 ? 'S' : 'N');
}

/*
 * For the work by hand: the almanac of both at the time found, where they are seen, the distance predicted, and the
 * reading with the index correction added to it
 */
void LunarTimeView::drawAlmanac() {
    char moonAltitude[24];
    char bodyAltitude[24];
    char distance[24];
    char read[24];
    format_dm(moonAltitude, sizeof(moonAltitude), rad2deg(found.at.moonAltitude));
    format_dm(bodyAltitude, sizeof(bodyAltitude), rad2deg(found.at.bodyAltitude));
    format_dm(distance, sizeof(distance), rad2deg(found.at.distance));
    format_dm(read, sizeof(read), rad2deg(reading));

    print_greenwich_place(SOLAR_MOON, found.julianDate);
    print_greenwich_place(body, found.julianDate);
    screen.printf("Alt %s, %s\n", moonAltitude, bodyAltitude);
    screen.printf("SD %.1f' Dist %s\n", rad2deg(found.at.moonRadius) * 60, distance);
    screen.printf("Read %s IC %+.1f'", read, rad2deg(indexCorrection) * 60);
}


// ************** The plan

static void pairs_found(const lunar_pair_t *found, const uint32_t total, void *context) {
    static_cast<LunarPlanView *>(context)->drawFound(found, total);
}

void LunarPlanView::enter() {
    first = 0;
    cursor = 0;
    count = 0;
    planned = 0;
    notice[0] = '\0';

    if (!situation_here_and_now(&situation)) {
        screen.message.show(parent, "No origin\nSet it in Positions");
        return;
    }

    if (!hold_page_memory(pairs, LUNAR_PAIR_CAPACITY, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    drawFound(pairs.get(), 0);

    timepoint_t now = situation.time;
    compute_julian_date(&now);
    count = list_lunar_pairs(now.julianDate, situation.position, pairs.get(), LUNAR_PAIR_CAPACITY, pairs_found, this);

    if (count == 0) {
        screen.message.show(parent, "No good pair now:\nthe Moon not up,\nor no body placed\nwell beside it");
        return;
    }

    readPlanned();
    draw();
}

uint32_t lunar_plan_marks(const plan_situation_t &situation, const lunar_pair_t *pairs, const uint32_t count) {
    uint32_t marks = 0;
    const bool opened = lunarPlan.begin();
    const plan_situation_t &plan = lunarPlan.situation();
    const bool here = opened && plan.position.latitude == situation.position.latitude &&
                      plan.position.longitude == situation.position.longitude;

    for (uint32_t n = 0; n < count && n < 32 && here; n++) {
        marks |= lunarPlan.holds(pairs[n].body) ? 1u << n : 0;
    }

    lunarPlan.end();
    return marks;
}

// The pairs in the plan marked, where the plan is of this place
void LunarPlanView::readPlanned() {
    planned = lunar_plan_marks(situation, pairs.get(), count);
}

bool LunarPlanView::notifyCharacter(const char c) {
    const int32_t line = arrow_step(c);
    const int32_t page = page_step(c);

    if (count == 0 || (line == 0 && page == 0)) {
        return false;
    }

    const int64_t moved = (int64_t) cursor + line + page * (int64_t) PAIR_WINDOW;
    cursor = moved < 0 ? 0 : moved >= count ? count - 1 : (uint32_t) moved;
    first = cursor < first ? cursor : cursor >= first + PAIR_WINDOW ? cursor + 1 - PAIR_WINDOW : first;
    draw();
    return false;
}

// The pair marked into the plan, or out of it
void LunarPlanView::notifyEnter() {
    if (count == 0) {
        return;
    }

    const bool inPlan = (planned >> cursor & 1) != 0;
    const bool done = toggle(pairs[cursor], inPlan);

    if (done) {
        planned ^= 1u << cursor;
    }

    strncpy(notice, done ? "" : "Plan NOT written", sizeof(notice) - 1);
    draw();
}

bool LunarPlanView::toggle(const lunar_pair_t &pair, const bool inPlan) {
    return lunar_plan_change(situation, pair, inPlan);
}

// A plan made at the first pair, for the situation; one of another place replaced
bool lunar_plan_change(const plan_situation_t &situation, const lunar_pair_t &pair, const bool inPlan) {
    const bool opened = lunarPlan.begin();
    const plan_situation_t &plan = lunarPlan.situation();
    const bool here = opened && plan.position.latitude == situation.position.latitude &&
                      plan.position.longitude == situation.position.longitude;
    const bool ready = here || lunarPlan.create(situation);
    const bool done = ready && (inPlan ? lunarPlan.remove(pair.body) : lunarPlan.add(pair));

    lunarPlan.end();

    if (!done) {
        LOG_ERROR("ER0562", "Lunar plan: body %u could not be %s", (unsigned) pair.body,
                  inPlan ? "taken out" : "put in");
    }

    return done;
}

void LunarPlanView::released() {
    pairs.reset();
}

void LunarPlanView::drawFound(const lunar_pair_t *found, const uint32_t total) {
    screen.clearScreen();
    drawLines(found, total, true);
    screen.update();
}

void LunarPlanView::draw() {
    screen.clearScreen();
    drawLines(pairs.get(), count, false);
    screen.update();
}

// The time and the count, the heading, then the pairs: the mark, in the plan, the distance, the limb and 0.1''s worth
void LunarPlanView::drawLines(const lunar_pair_t *list, const uint32_t total, const bool searching) {
    screen.printf("%02lu:%02lu %lu%s\n", (unsigned long) situation.time.hour, (unsigned long) situation.time.minute,
                  (unsigned long) total, searching ? " found..." : " by the Moon");

    if (notice[0] != '\0') {
        screen.println(notice);
    } else {
        screen.println("  Body     Dist L 0.1'");
    }

    for (uint32_t n = searching ? 0 : first; n < (searching ? 0 : first) + PAIR_WINDOW && n < total; n++) {
        const lunar_pair_t &pair = list[n];
        const bool marked = !searching && n == cursor;
        const bool inPlan = !searching && (planned >> n & 1) != 0;

        screen.printf("%s%c%-8.8s %3.0f° %c %3.0fs\n", marked ? "▶" : " ", inPlan ? '+' : ' ',
                      starNames.getName(pair.body).buffer, rad2deg(pair.at.distance), pair.at.farLimb ? 'F' : 'N',
                      lunar_tenth_worth(pair.rate));
    }
}
