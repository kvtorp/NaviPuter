#include "stars_ui.h"
#include <angles.h>
#include <device_clock.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <observation_plan.h>
#include <persistence.h>
#include <places.h>
#include <waypoints_ui.h>
#include <math.h>
#include <string.h>

// Find, for the plan's place: the waypoint is taken back to the wizard
static FindWaypoint planWaypointFinder("Waypoint", FIND_CHOOSE);

static const char *const SITUATION_CHOICES[] = { "Now, at the origin", "Another time, place", "Neither: bodies only" };
static const char *const PLACE_CHOICES[] = { "Origin", "Destination", "Fix", "A waypoint" };

double whole_azimuth(const double azimuth) {
    return fmod(round(rad2deg(azimuth)), 360.0);
}

static const char *bodies_word(const uint32_t count) {
    return count == 1 ? "body" : "bodies";
}

static const char *place_name(const plan_place_t place) {
    return place == PLAN_PLACE_ORIGIN ? ORIGIN_WAYPOINT :
           place == PLAN_PLACE_DESTINATION ? DESTINATION_WAYPOINT :
           place == PLAN_PLACE_FIX ? FIX_WAYPOINT : "";
}

bool situation_here_and_now(plan_situation_t *situation) {
    const position_p origin = places.origin();

    if (origin.provenance == NOT_SET) {
        return false;
    }

    *situation = plan_situation_t();
    situation->known = true;
    situation->time = get_now();
    situation->place = PLAN_PLACE_ORIGIN;
    strncpy(situation->placeName.buffer, place_name(PLAN_PLACE_ORIGIN), FILE_STRING_LENGTH);
    situation->position = origin.position;
    return true;
}


// ************** New

void PlanWizard::openHereAndNow(Page *returnTo) {
    hereAndNow = true;
    open(returnTo);
}

void PlanWizard::enter() {
    situation = plan_situation_t();
    const bool given = hereAndNow && situation_here_and_now(&situation);
    hereAndNow = false;

    if (given) {
        start();
        return;
    }

    askSituation();
}

void PlanWizard::askSituation() {
    state = SITUATION_ASKED;
    situationInput.question = "Plan the sights for";
    situationInput.choices = SITUATION_CHOICES;
    situationInput.count = sizeof(SITUATION_CHOICES) / sizeof(SITUATION_CHOICES[0]);
    situationInput.open(this);
}

void PlanWizard::askPlace() {
    state = PLACE_ASKED;
    placeInput.question = "Plan the sights at";
    placeInput.choices = PLACE_CHOICES;
    placeInput.count = sizeof(PLACE_CHOICES) / sizeof(PLACE_CHOICES[0]);
    placeInput.open(this);
}

void PlanWizard::askBody() {
    state = BODY_ASKED;
    bodyInput.showUntilTyped(idleText);
    bodyInput.open(this);
}

bool PlanWizard::placeFrom(const plan_place_t place) {
    const position_p position = place == PLAN_PLACE_ORIGIN ? places.origin() :
                                place == PLAN_PLACE_DESTINATION ? places.destination() : places.fix();

    if (position.provenance == NOT_SET) {
        return false;
    }

    situation.place = place;
    situation.placeName = {};
    strncpy(situation.placeName.buffer, place_name(place), FILE_STRING_LENGTH);
    situation.position = position.position;
    return true;
}

void PlanWizard::resume() {
    switch (state) {
        case SITUATION_ASKED:
            break;

        case SITUATION_AGAIN:
            askSituation();
            return;

        case DATE_ASKED:
            if (!dateInput.set) {
                leave();
                return;
            }

            situation.time.year = dateInput.year();
            situation.time.month = dateInput.month();
            situation.time.day = dateInput.day();
            state = TIME_ASKED;
            timeInput.reference = get_now();
            timeInput.reference.year = situation.time.year;
            timeInput.reference.month = situation.time.month;
            timeInput.reference.day = situation.time.day;
            timeInput.referenceLabel = "Now";
            timeInput.open(this);
            return;

        case TIME_ASKED:
            if (!timeInput.set) {
                leave();
                return;
            }

            situation.time.hour = timeInput.hour();
            situation.time.minute = timeInput.minute();
            situation.time.second = timeInput.second();
            askPlace();
            return;

        case PLACE_ASKED:
            if (!placeInput.set) {
                leave();
                return;
            }

            if (placeInput.chosen == 3) {
                state = WAYPOINT_ASKED;
                planWaypointFinder.open(this);
                return;
            }

            if (!placeFrom((plan_place_t) (placeInput.chosen + 1))) {
                state = PLACE_AGAIN;
                screen.message.show(this, "Not set\nChoose another place");
                return;
            }

            situation.known = true;
            start();
            return;

        case PLACE_AGAIN:
            askPlace();
            return;

        case WAYPOINT_ASKED:
            if (!planWaypointFinder.set) {
                leave();
                return;
            }

            situation.known = true;
            situation.place = PLAN_PLACE_WAYPOINT;
            situation.placeName = planWaypointFinder.choice().name;
            situation.position = planWaypointFinder.choice().position;
            start();
            return;

        case BODY_ASKED:
            if (!bodyInput.set) {
                leave();
                return;
            }

            addBody();
            return;
    }

    // The situation chosen: now at the origin, another, or neither
    if (!situationInput.set) {
        leave();
        return;
    }

    if (situationInput.chosen == 1) {
        state = DATE_ASKED;
        dateInput.reference = get_now();
        dateInput.referenceLabel = "Now";
        dateInput.open(this);
        return;
    }

    if (situationInput.chosen == 2) {
        start();
        return;
    }

    if (!situation_here_and_now(&situation)) {
        state = SITUATION_AGAIN;
        screen.message.show(this, "No origin set\nChoose another place");
        return;
    }

    start();
}

void PlanWizard::start() {
    const bool made = observationPlan.create(situation);
    observationPlan.end();

    if (!made) {
        LOG_ERROR("ER0543", "The observation plan could not be made");
        screen.message.show(parent, "Plan could not\nbe made");
        return;
    }

    if (situation.known) {
        snprintf(idleText, sizeof(idleText), "New plan\n%04lu-%02lu-%02lu %02lu:%02lu\nat %s\n\nFirst body, or Esc",
                 (unsigned long) situation.time.year, (unsigned long) situation.time.month,
                 (unsigned long) situation.time.day, (unsigned long) situation.time.hour,
                 (unsigned long) situation.time.minute, situation.placeName.buffer);
    } else {
        snprintf(idleText, sizeof(idleText), "New plan\nBodies only\n\nFirst body, or Esc");
    }

    askBody();
}

void PlanWizard::addBody() {
    planned_body_t added;
    const bool opened = observationPlan.begin();
    const bool saved = opened && observationPlan.add(bodyInput.body, Persistence.getHeightOfEye(), &added);
    const uint32_t count = observationPlan.count();
    observationPlan.end();

    if (!saved) {
        LOG_ERROR("ER0544", "Body %u could not be added to the plan", (unsigned) bodyInput.body);
        screen.message.show(parent, "Body could not be\nadded to the plan");
        return;
    }

    const char *name = starNames.getName(bodyInput.body).buffer;

    if (added.placed) {
        snprintf(idleText, sizeof(idleText), "Plan: %lu %s\nAdded %s\nAlt %.0f° Az %.0f°\n\nNext body, or Esc",
                 (unsigned long) count, bodies_word(count), name, rad2deg(added.altitude),
                 whole_azimuth(added.azimuth));
    } else {
        snprintf(idleText, sizeof(idleText), "Plan: %lu %s\nAdded %s\n\nNext body, or Esc", (unsigned long) count,
                 bodies_word(count), name);
    }

    askBody();
}


// ************** Show

void ShowPlan::enter() {
    first = 0;
    draw();
}

bool ShowPlan::notifyCharacter(const char c) {
    const bool opened = observationPlan.begin();
    const uint32_t count = observationPlan.count();
    const uint32_t window = opened && observationPlan.situation().known ? 4 : 5;
    observationPlan.end();

    switch (c) {
        case ';':
            first = first >= window ? first - window : 0;
            break;
        case '.':
            first = first + window < count ? first + window : first;
            break;
        default:
            leave();
            return false;
    }

    draw();
    return false;
}

void ShowPlan::draw() {
    screen.clearScreen();
    wrapDraw();
    observationPlan.end();
    screen.update();
}

// The time and place on two lines, then four bodies; without them, a line saying so, then five
void ShowPlan::wrapDraw() {
    const bool opened = observationPlan.begin();

    if (!opened) {
        screen.println("No plan");
        return;
    }

    const plan_situation_t &situation = observationPlan.situation();
    const uint32_t count = observationPlan.count();
    uint32_t window = 5;

    if (situation.known) {
        window = 4;
        screen.printf("%04lu-%02lu-%02lu %02lu:%02lu\n", (unsigned long) situation.time.year,
                      (unsigned long) situation.time.month, (unsigned long) situation.time.day,
                      (unsigned long) situation.time.hour, (unsigned long) situation.time.minute);
        screen.printf("%-12.12s Alt  Az\n", situation.placeName.buffer);
    } else {
        screen.println("Bodies only");
    }

    if (count == 0) {
        screen.println("No bodies");
        return;
    }

    planned_body_t body;

    for (uint32_t n = first; n < first + window && n < count; n++) {
        const bool read = observationPlan.get(n, &body);
        const char *name = read ? starNames.getName(body.body).buffer : "Not readable";

        if (read && body.placed) {
            screen.printf("%-12.12s %3.0f %3.0f\n", name, rad2deg(body.altitude), whole_azimuth(body.azimuth));
            continue;
        }

        screen.println(name);
    }
}


// ************** Clear

bool ClearPlan::ask(char *text, const size_t size) {
    const bool opened = observationPlan.begin();
    const uint32_t count = opened ? observationPlan.count() : 0;
    const bool timed = opened && observationPlan.situation().known;
    observationPlan.end();

    if (count == 0 && !timed) {
        snprintf(text, size, "The plan is empty");
        return false;
    }

    snprintf(text, size, "Clear the plan,\n%lu %s?", (unsigned long) count, count == 1 ? "body" : "bodies");
    return true;
}

void ClearPlan::act() {
    const bool cleared = observationPlan.clear();

    screen.message.show(parent, cleared ? "Plan cleared" : "Plan could not\nbe cleared");
}
