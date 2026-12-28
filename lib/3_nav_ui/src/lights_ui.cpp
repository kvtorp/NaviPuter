#include "lights_ui.h"
#include <collections.h>
#include <places.h>
#include <string.h>

// Whether any collection looked up by name has a copy to read: those without a name index are seen near alone (the
// user, 2026-12-19: the lighthouses and the harbours are looked for, the navigational lights seen in Nearby)
static bool any_present() {
    bool present = false;

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        present = present || (collection(number).hasIndex() && collection(number).present());
    }

    return present;
}

static uint32_t all_places() {
    uint32_t count = 0;

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        count += collection(number).hasIndex() ? collection(number).count() : 0;
    }

    return count;
}

void FindLight::enter() {
    state = CHOOSING;
    input = {};
    foundCount = 0;

    if (!any_present()) {
        collections_done();
        screen.message.show(parent, card_mounted() ? "Charted: no copy\ncan be read\nFile check, repair"
                                                   : "Charted: on the\ncard only");
        return;
    }

    lookup();
    drawChoices();
}

// What is typed looked up in every collection with an index; the places taken in turn from each, the first of each
// first. The number found
uint8_t charted_lookup(const lookup_seq &input, charted_place_t *found) {
    index_result_t each[COLLECTION_COUNT];
    uint8_t taken[COLLECTION_COUNT] = {};

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        each[number] = input.length > 0 ? collection(number).lookup(input) : index_result_t();
    }

    uint8_t count = 0;
    bool more = true;

    while (more && count < CHARTED_FOUND) {
        more = false;

        for (uint8_t number = 0; number < COLLECTION_COUNT && count < CHARTED_FOUND; number++) {
            if (taken[number] < each[number].count) {
                found[count] = { number, each[number].results[taken[number]] };
                count++;
                taken[number]++;
                more = true;
            }
        }
    }

    collections_done();
    return count;
}

void FindLight::lookup() {
    foundCount = charted_lookup(input, found);
}

void FindLight::drawChoices() {
    waypoint_t place;

    screen.clearScreen();

    if (input.length == 0) {
        screen.printf("%lu charted places\nType a name, or an\nAdmiralty number", (unsigned long) all_places());
        screen.update();
        collections_done();
        return;
    }

    if (foundCount == 0) {
        screen.print("No places match");
    }

    for (uint8_t n = 0; n < foundCount; n++) {
        const bool read = collection(found[n].collection).get(found[n].slot, &place);
        const char *end = n + 1 < foundCount ? "\n" : "";
        screen.printf("%s%s%s", place_mark(found[n].collection, read ? place.description.buffer : ""),
                      read ? place.name.buffer : "? not readable", end);
    }

    screen.update();
    collections_done();
}

void FindLight::drawChosen() {
    char positionText[32];
    format_position(positionText, sizeof(positionText), chosen.position);

    screen.clearScreen();
    // The name alone on the first line, so that it never breaks; the number is never used, and not shown
    screen.printf("%s%s\n", place_mark(chosenCollection, chosen.description.buffer), chosen.name.buffer);
    screen.printf("%s\n", chosen.description.buffer[0] != 0 ? chosen.description.buffer : "Character unknown");
    screen.printf("%s\n", positionText);
    screen.println("1: Origin");
    screen.print("2: Destination");
    screen.update();
}

lookup_seq charted_sequence(const file_string &typed) {
    lookup_seq sequence = {};

    for (int n = 0; n < FILE_STRING_LENGTH && typed.buffer[n] != 0; n++) {
        if (Index::isLegalCharacter(typed.buffer[n])) {
            sequence.buffer[sequence.length] = Index::getIndexEdge(typed.buffer[n]);
            sequence.length++;
        }
    }

    return sequence;
}

bool FindLight::notifyCharacter(const char c) {
    if (state == SHOWING) {
        if (c == '1' || c == '2') {
            setPlace(c == '1');
        }

        return false;
    }

    if (input.length >= FILE_STRING_LENGTH || !Index::isLegalCharacter(c)) {
        return false;
    }

    input.buffer[input.length] = Index::getIndexEdge(c);
    input.length++;
    lookup();
    drawChoices();

    return true;
}

// Completed as far as every collection with a place of what is typed agrees: each one's completion, cut where they part
void FindLight::notifyTab() {
    if (state != CHOOSING) {
        return;
    }

    file_string typed = {};
    strncpy(typed.buffer, keys.text(), FILE_STRING_LENGTH);
    file_string agreed = {};
    bool any = false;

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        Collection &places = collection(number);

        if (places.lookup(places.sanitise(typed)).count == 0) {
            continue;
        }

        file_string completed = typed;
        places.autocomplete(&completed);
        size_t same = 0;

        while (any && same < FILE_STRING_LENGTH && agreed.buffer[same] != 0 &&
               agreed.buffer[same] == completed.buffer[same]) {
            same++;
        }

        if (any) {
            agreed.buffer[same] = 0;
        }

        if (!any) {
            agreed = completed;
        }

        any = true;
    }

    collections_done();

    if (!any || strlen(agreed.buffer) < strlen(typed.buffer)) {
        return;
    }

    keys.setText(agreed.buffer);
    input = charted_sequence(agreed);
    lookup();
    drawChoices();
}

void FindLight::notifyDel() {
    if (state != CHOOSING || input.length == 0) {
        return;
    }

    input.length--;
    lookup();
    drawChoices();
}

// Enter takes the first place found by what was typed; nothing typed, nothing. Enter does nothing to a place shown
void FindLight::notifyEnter() {
    if (state != CHOOSING || input.length == 0) {
        return;
    }

    const bool read = foundCount > 0 && collection(found[0].collection).get(found[0].slot, &chosen);
    chosenCollection = foundCount > 0 ? found[0].collection : 0;
    collections_done();

    if (!read) {
        return;
    }

    keys.clearPrompt();
    state = SHOWING;
    drawChosen();
}

// The place chosen fills the origin, or the destination: its position, its description, a collection's provenance
void FindLight::setPlace(const bool origin) {
    char text[MESSAGE_LENGTH];

    const bool saved = origin ? places.setOrigin(chosen.position, PROVIDED, WAYPOINT_COLLECTION, chosen.description)
                              : places.setDestination(chosen.position, PROVIDED, WAYPOINT_COLLECTION,
                                                      chosen.description);
    snprintf(text, sizeof(text), "%s\n%s\n%.21s%s", origin ? "Origin:" : "Destination:", chosen.name.buffer,
             chosen.description.buffer, saved ? "" : "\nNOT saved");
    screen.message.show(parent, text, chosen.position);
}
