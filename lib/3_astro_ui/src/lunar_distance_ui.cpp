#include "stars_ui.h"
#include <angles.h>
#include <calendar.h>
#include <device_clock.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <places.h>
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

// The pairs kept: more than fill the screen twice
static constexpr uint32_t LUNAR_PAIR_CAPACITY = 16;

// Under the time and the heading, a pair a line
static constexpr uint32_t PAIR_WINDOW = SCREEN_LINES - 2;

static const char *limb_text(const lunar_distance_t &distance) {
    return distance.farLimb ? "Far limb" : "Near limb";
}

// Seconds of time in 0.1' of the distance
static double tenth_worth(const double rate) {
    return fabs(rate) > 0 ? TENTH_OF_A_MINUTE / fabs(rate) : INFINITY;
}

static void print_time_of_day(const char *label, const double julianDate) {
    const timepoint_t time = time_at(julianDate);

    screen.printf("%s %02lu:%02lu:%02lu UTC\n", label, (unsigned long) time.hour, (unsigned long) time.minute,
                  (unsigned long) time.second);
}


// ************** The wizard

void LunarDistanceWizard::enter() {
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
    static const char *const NAMES[] = { ORIGIN_WAYPOINT, DESTINATION_WAYPOINT, FIX_WAYPOINT };
    const position_p place = chosen == 0 ? places.origin() : chosen == 1 ? places.destination() : places.fix();

    if (place.provenance == NOT_SET) {
        return false;
    }

    position = place.position;
    strncpy(placeName, NAMES[chosen], FILE_STRING_LENGTH);
    placeName[FILE_STRING_LENGTH] = '\0';
    return true;
}

void LunarDistanceWizard::askBody() {
    state = BODY_ASKED;
    bodyInput.showUntilTyped("Lunar distance to\nthe Moon from a star,\na planet or the Sun");
    bodyInput.open(this);
}

void LunarDistanceWizard::askTime() {
    state = TIME_ASKED;
    snprintf(timeText, sizeof(timeText), "Moon - %s\nat %s", starNames.getName(body).buffer, placeName);
    timeInput.reference = get_now();
    timeInput.context = timeText;
    timeInput.open(this);
}

// The watch's time on the device clock's date, past midnight UTC the next; the limb to measure to above the distance
void LunarDistanceWizard::askDistance() {
    bool nextDay = false;
    timepoint_t watchTime = time_of_day_after(get_now(), timeInput.hour(), timeInput.minute(), timeInput.second(),
                                              &nextDay);

    watchTime.day += timeInput.days();
    normalise_date(&watchTime.year, &watchTime.month, &watchTime.day);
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
    snprintf(distanceText, sizeof(distanceText), "Moon - %s\n%s, %s\n%02lu:%02lu:%02lu, about %s",
             starNames.getName(body).buffer, limb_text(predicted),
             predicted.hornMargin < LUNAR_PAIR_HORN_MARGIN ? "near a horn" : "bright", (unsigned long) watchTime.hour,
             (unsigned long) watchTime.minute, (unsigned long) watchTime.second, around);

    state = DISTANCE_ASKED;
    distanceInput.label = "Sextant distance";
    distanceInput.context = distanceText;
    distanceInput.open(this);
}

void LunarDistanceWizard::solve() {
    const bool solved = lunar_time(body, distanceInput.altitude, watch, position, &timeView.found);

    state = SOLVED;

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
    timeView.open(this);
}

// Esc at any step goes back to the menu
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
            strncpy(placeName, lunarWaypointFinder.choice().name.buffer, FILE_STRING_LENGTH);
            placeName[FILE_STRING_LENGTH] = '\0';
            askBody();
            return;

        case BODY_ASKED:
            if (!bodyInput.set) {
                leave();
                return;
            }

            if (bodyInput.body == SOLAR_MOON) {
                screen.message.show(this, "The Moon to itself:\nchoose another body");
                state = PLACE_AGAIN;
                return;
            }

            body = bodyInput.body;
            askTime();
            return;

        case TIME_ASKED:
            if (!timeInput.set) {
                leave();
                return;
            }

            askDistance();
            return;

        case DISTANCE_ASKED:
            if (!distanceInput.set) {
                leave();
                return;
            }

            solve();
            return;

        case SOLVED:
            leave();
            return;
    }
}


// ************** The time found

void LunarTimeView::enter() {
    almanacShown = false;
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
    screen.printf("0.1' %.0f s, 10 nm %.0f s\n", tenth_worth(found.rate), found.positionSeconds);
    screen.printf("%s, %.1f'/h\n", limb_text(found.at), fabs(found.rate) * ARCMINUTES_AN_HOUR);
    screen.print("The clock is not set\n. almanac");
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

// For the work by hand: the almanac of both at the time found, where they are seen, and the distance
void LunarTimeView::drawAlmanac() {
    char moonAltitude[24];
    char bodyAltitude[24];
    char distance[24];
    format_dm(moonAltitude, sizeof(moonAltitude), rad2deg(found.at.moonAltitude));
    format_dm(bodyAltitude, sizeof(bodyAltitude), rad2deg(found.at.bodyAltitude));
    format_dm(distance, sizeof(distance), rad2deg(found.at.distance));

    print_greenwich_place(SOLAR_MOON, found.julianDate);
    print_greenwich_place(body, found.julianDate);
    screen.printf("Alt %s, %s\n", moonAltitude, bodyAltitude);
    screen.printf("SD %.1f' Dist %s", rad2deg(found.at.moonRadius) * 60, distance);
}


// ************** The pairs

void LunarPairsView::enter() {
    first = 0;
    count = 0;

    if (!situation_here_and_now(&situation)) {
        screen.message.show(parent, "No origin\nSet it in Positions");
        return;
    }

    if (!hold_page_memory(pairs, LUNAR_PAIR_CAPACITY, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    screen.clearScreen();
    screen.println("Placing the bodies...");
    screen.update();

    timepoint_t now = situation.time;
    compute_julian_date(&now);
    count = list_lunar_pairs(now.julianDate, situation.position, pairs.get(), LUNAR_PAIR_CAPACITY);

    if (count == 0) {
        screen.message.show(parent, "No good pair now:\nthe Moon not up,\nor no body placed\nwell beside it");
        return;
    }

    draw();
}

bool LunarPairsView::notifyCharacter(const char c) {
    if (scroll_list(c, &first, PAIR_WINDOW, count)) {
        draw();
    }

    return false;
}

void LunarPairsView::released() {
    pairs.reset();
}

// The time and the count, the heading, then the pairs: the distance, the limb and what 0.1' is worth
void LunarPairsView::draw() {
    screen.clearScreen();
    screen.printf("%02lu:%02lu %lu by the Moon\n", (unsigned long) situation.time.hour,
                  (unsigned long) situation.time.minute, (unsigned long) count);
    screen.println("Body       Dist L 0.1'");

    for (uint32_t n = first; n < first + PAIR_WINDOW && n < count; n++) {
        const lunar_pair_t &pair = pairs[n];
        screen.printf("%-10.10s %3.0f° %c %3.0fs\n", starNames.getName(pair.body).buffer,
                      rad2deg(pair.at.distance), pair.at.farLimb ? 'F' : 'N', tenth_worth(pair.rate));
    }

    screen.update();
}
