#include "waypoints_ui.h"
#include <waypoint_library.h>
#include <persistence.h>
#include <places.h>
#include <route_book.h>
#include <geodesy.h>
#include <string.h>

// A waypoint as it is shown: WP<number> and its name; a place by its name alone
static void label(char *text, const size_t size, const waypoint_t &waypoint) {
    if (is_place_number(waypoint.number)) {
        snprintf(text, size, "%s", waypoint.name.buffer);
        return;
    }

    snprintf(text, size, "WP%lu %s", (unsigned long) waypoint.number, waypoint.name.buffer);
}

// The lines of a message: a waypoint's number, then its name; a place's name alone
static void describe(char *text, const size_t size, const char *heading, const waypoint_t &waypoint) {
    if (is_place_number(waypoint.number)) {
        snprintf(text, size, "%s\n%s", heading, waypoint.name.buffer);
        return;
    }

    snprintf(text, size, "%s WP%lu\n%s", heading, (unsigned long) waypoint.number, waypoint.name.buffer);
}

// A waypoint added, and what became of it on the screen; its name may have been given a suffix. A calculated one says
// so, as the places do
static void add_and_show(Page *parent, waypoint_t *waypoint) {
    char text[MESSAGE_LENGTH];
    const bool added = waypointLibrary.add(waypoint);

    if (!added) {
        screen.message.show(parent, "Waypoint\nNOT saved");
        return;
    }

    describe(text, sizeof(text), "Saved", *waypoint);
    strncat(text, waypoint->provenance == WAYPOINT_CALCULATED ? "\ncalculated" : "", sizeof(text) - strlen(text) - 1);
    screen.message.show(parent, text, waypoint->position);
}


// ************** Find

void FindWaypoint::enter() {
    set = false;
    state = CHOOSING;
    input = {};
    found = waypointLibrary.lookup(input);
    drawChoices();
}

void FindWaypoint::drawChoices() {
    waypoint_t waypoint;
    char text[48];

    screen.clearScreen();

    if (found.count == 0) {
        screen.print("No waypoints match");
    }

    // One line each: the number, then as much of the name as fits
    for (int n = 0; n < found.count; n++) {
        const bool read = waypointLibrary.get(found.results[n], &waypoint);
        const char *end = n + 1 < found.count ? "\n" : "";

        if (read) {
            label(text, sizeof(text), waypoint);
            screen.printf("%s%s", text, end);
        } else {
            screen.printf("? not readable%s", end);
        }
    }

    screen.update();
}

void FindWaypoint::drawChosen() {
    char positionText[32];
    format_position(positionText, sizeof(positionText), chosen.position);

    screen.clearScreen();
    char text[48];
    label(text, sizeof(text), chosen);
    screen.printf("%s\n%s\n", text, positionText);
    screen.println("1: Origin");
    screen.println("2: Destination");

    // One that lives only for routes goes with them, not on its own
    screen.print(chosen.routeOnly ? "In a route: kept for it" : "3: Delete");
    screen.update();
}

bool FindWaypoint::notifyCharacter(const char c) {
    if (state != CHOOSING) {
        act(c);
        return false;
    }

    if (input.length >= FILE_STRING_LENGTH || !Index::isLegalCharacter(c)) {
        return false;
    }

    input.buffer[input.length] = Index::getIndexEdge(c);
    input.length++;
    found = waypointLibrary.lookup(input);
    drawChoices();

    return true;
}

void FindWaypoint::notifyTab() {
    if (state != CHOOSING) {
        return;
    }

    file_string typed = {};
    strncpy(typed.buffer, keys.text(), FILE_STRING_LENGTH);
    waypointLibrary.autocomplete(&typed);
    keys.setText(typed.buffer);

    input = {};

    for (int n = 0; n < FILE_STRING_LENGTH && typed.buffer[n] != 0; n++) {
        if (Index::isLegalCharacter(typed.buffer[n])) {
            input.buffer[input.length] = Index::getIndexEdge(typed.buffer[n]);
            input.length++;
        }
    }

    found = waypointLibrary.lookup(input);
    drawChoices();
}

void FindWaypoint::notifyDel() {
    if (state != CHOOSING || input.length == 0) {
        return;
    }

    input.length--;
    found = waypointLibrary.lookup(input);
    drawChoices();
}

// Enter takes the first waypoint found by what was typed; nothing typed, nothing: the first of all is only first by
// number. Enter does nothing to a waypoint shown
void FindWaypoint::notifyEnter() {
    if (state != CHOOSING || input.length == 0) {
        return;
    }

    const bool read = found.count > 0 && waypointLibrary.get(found.results[0], &chosen);

    if (!read) {
        return;
    }

    keys.clearPrompt();

    if (use == FIND_CHOOSE) {
        set = true;
        leave();
        return;
    }

    if (use != FIND_ANY) {
        setPlace(use == FIND_ORIGIN);
        return;
    }

    state = SHOWING;
    drawChosen();
}

// What a key does to the waypoint shown: 1 origin, 2 destination, 3 delete, after the question, which 0 answers and
// 1 does not; other keys nothing, Esc leaves
void FindWaypoint::act(const char c) {
    char text[MESSAGE_LENGTH];

    if (state == CONFIRMING && c == '0') {
        bool kept = false;
        const bool removed = routeBook.deleteWaypoint(chosen.slot, &kept);
        describe(text, sizeof(text), !removed ? "NOT deleted" : kept ? "For routes:" : "Deleted", chosen);
        strncat(text, removed && kept ? "\nkept, found by its\nnumber only" : "", sizeof(text) - strlen(text) - 1);
        screen.message.show(parent, text);
        return;
    }

    if (state == CONFIRMING && c == '1') {
        state = SHOWING;
        drawChosen();
        return;
    }

    if (state == SHOWING && c == '3' && !chosen.routeOnly) {
        state = CONFIRMING;
        const uint32_t held = routeBook.pointsNaming(chosen.number);
        screen.clearScreen();
        label(text, sizeof(text), chosen);
        screen.printf("Delete\n%s?\n", text);

        if (held > 0) {
            screen.printf("In %lu route point%s:\nkept for the routes\n", (unsigned long) held, held == 1 ? "" : "s");
        }

        screen.printBottomCorners("1: Keep", "0: Delete");
        screen.update();
        return;
    }

    if (state == SHOWING && (c == '1' || c == '2')) {
        setPlace(c == '1');
    }
}

// The waypoint chosen made the origin, or the destination, and the message says which it is
void FindWaypoint::setPlace(const bool origin) {
    char text[MESSAGE_LENGTH];

    const bool saved = origin ? places.setOrigin(chosen.position, PROVIDED, chosen.provenance)
                              : places.setDestination(chosen.position, PROVIDED, chosen.provenance);
    describe(text, sizeof(text), origin ? "Origin:" : "Destination:", chosen);
    strncat(text, saved ? "" : "\nNOT saved", sizeof(text) - strlen(text) - 1);
    screen.message.show(parent, text, chosen.position);
}


// ************** From last fix

void PlaceFromFix::enter() {
    const position_p fix = places.fix();

    if (fix.provenance == NOT_SET) {
        screen.message.show(parent, "No fix\nCalculate first");
        return;
    }

    const bool saved = origin ? places.setOrigin(fix.position, fix.provenance, WAYPOINT_FROM_FIX)
                              : places.setDestination(fix.position, fix.provenance, WAYPOINT_FROM_FIX);
    char text[MESSAGE_LENGTH];
    snprintf(text, sizeof(text), "%s the fix%s%s", origin ? "Origin:" : "Destination:",
             fix.provenance == CALCULATED ? "\ncalculated" : "", saved ? "" : "\nNOT saved");
    screen.message.show(parent, text, fix.position);
}


// ************** New

// Typed against the origin, as a position is everywhere
void NewWaypoint::enter() {
    const position_p origin = places.origin();
    latitudeInput.hasReference = origin.provenance != NOT_SET;
    latitudeInput.reference = origin.position.latitude;
    longitudeInput.hasReference = origin.provenance != NOT_SET;
    longitudeInput.reference = origin.position.longitude;

    state = NAME;
    nameInput.open(this);
}

void NewWaypoint::resume() {
    switch (state) {
        case NAME:
            if (!nameInput.set) {
                leave();
                return;
            }

            state = LATITUDE;
            latitudeInput.open(this);
            return;

        case LATITUDE:
            if (!latitudeInput.set) {
                leave();
                return;
            }

            state = LONGITUDE;
            longitudeInput.open(this);
            return;

        case LONGITUDE:
            break;
    }

    if (!longitudeInput.set) {
        leave();
        return;
    }

    waypoint_t waypoint;
    waypoint.name = nameInput.name;
    waypoint.position = position_at_lat_lon(latitudeInput.degrees, longitudeInput.degrees);
    waypoint.provenance = WAYPOINT_TYPED;
    add_and_show(parent, &waypoint);
}


// ************** Save the fix, the origin

// The fix is FIX, as From last fix has it: calculated where the calculation did not converge
void SavePositionWaypoint::enter() {
    const position_p place = fromFix ? places.fix() : places.origin();

    if (place.provenance == NOT_SET) {
        screen.message.show(parent, fromFix ? "No fix to save\nCalculate first" : "No origin to save");
        return;
    }

    position = place.position;
    calculated = place.provenance == CALCULATED;
    nameInput.open(this);
}

void SavePositionWaypoint::resume() {
    if (!nameInput.set) {
        leave();
        return;
    }

    waypoint_t waypoint;
    waypoint.name = nameInput.name;
    waypoint.position = position;
    waypoint.provenance = calculated ? WAYPOINT_CALCULATED : fromFix ? WAYPOINT_FROM_FIX : WAYPOINT_FROM_ORIGIN;
    add_and_show(parent, &waypoint);
}


// ************** Maintenance

// The deleted slots go for good: a deleted waypoint can no longer be brought back
bool CompactWaypoints::ask(char *text, const size_t size) {
    const uint32_t slots = waypointLibrary.slotCount();
    const uint32_t waypoints = waypointLibrary.count();
    const uint32_t deleted = slots - waypoints;

    snprintf(text, size, deleted == 0 ? "Waypoints\n%lu kept\nNo slots deleted" :
                                        "Waypoints\n%lu kept\n%lu slots deleted\n\nCompact them away?",
             (unsigned long) waypoints, (unsigned long) deleted);
    return deleted > 0;
}

void CompactWaypoints::act() {
    uint32_t moved = 0;
    char text[MESSAGE_LENGTH];

    screen.clearScreen();
    screen.println("Waypoints");
    screen.print("Compacting");
    screen.update();

    const bool compacted = waypointLibrary.compact(&moved);
    snprintf(text, sizeof(text), "Waypoints %s\n%lu moved\n%lu kept", compacted ? "compacted" : "NOT compacted",
             (unsigned long) moved, (unsigned long) waypointLibrary.count());
    screen.message.show(parent, text);
}
