#include "lights_ui.h"
#include <collections.h>
#include <places.h>
#include <string.h>

// Where the lights come from, wherever one is shown (ODbL; info/lights().md, licenses/)
static constexpr const char *LIGHTS_ATTRIBUTION = "(c) OpenStreetMap, ODbL";

void FindLight::enter() {
    state = CHOOSING;
    input = {};
    found = {};

    if (!lights().present()) {
        lights_done();
        screen.message.show(parent, card_mounted() ? "Lights: no copy\ncan be read\nFile check, repair"
                                                   : "Lights: on the\ncard only");
        return;
    }

    found = lights().lookup(input);
    drawChoices();
}

void FindLight::drawChoices() {
    waypoint_t light;

    screen.clearScreen();

    if (input.length == 0) {
        screen.printf("%lu lights\nType a name, or WP\nand a number\n%s", (unsigned long) lights().count(),
                      LIGHTS_ATTRIBUTION);
        screen.update();
        lights_done();
        return;
    }

    if (found.count == 0) {
        screen.print("No lights match");
    }

    for (int n = 0; n < found.count; n++) {
        const bool read = lights().get(found.results[n], &light);
        const char *end = n + 1 < found.count ? "\n" : "";
        screen.printf("%s%s", read ? light.name.buffer : "? not readable", end);
    }

    screen.update();
    lights_done();
}

void FindLight::drawChosen() {
    char positionText[32];
    format_position(positionText, sizeof(positionText), chosen.position);

    screen.clearScreen();
    screen.printf("WP%lu %s\n", (unsigned long) chosen.number, chosen.name.buffer);
    screen.printf("%s\n", chosen.description.buffer[0] != 0 ? chosen.description.buffer : "Character unknown");
    screen.printf("%s\n", positionText);
    screen.println("1: Origin");
    screen.println("2: Destination");
    screen.print(LIGHTS_ATTRIBUTION);
    screen.update();
}

static lookup_seq typed_sequence(const file_string &typed) {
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
    found = lights().lookup(input);
    drawChoices();

    return true;
}

void FindLight::notifyTab() {
    if (state != CHOOSING) {
        return;
    }

    file_string typed = {};
    strncpy(typed.buffer, keys.text(), FILE_STRING_LENGTH);
    lights().autocomplete(&typed);
    lights_done();
    keys.setText(typed.buffer);

    input = typed_sequence(typed);
    found = lights().lookup(input);
    drawChoices();
}

void FindLight::notifyDel() {
    if (state != CHOOSING || input.length == 0) {
        return;
    }

    input.length--;
    found = lights().lookup(input);
    drawChoices();
}

// Enter takes the first light found by what was typed; nothing typed, nothing. Enter does nothing to a light shown
void FindLight::notifyEnter() {
    if (state != CHOOSING || input.length == 0) {
        return;
    }

    const bool read = found.count > 0 && lights().get(found.results[0], &chosen);
    lights_done();

    if (!read) {
        return;
    }

    keys.clearPrompt();
    state = SHOWING;
    drawChosen();
}

// The light chosen fills the origin, or the destination: its position, its character, a collection's provenance
void FindLight::setPlace(const bool origin) {
    char text[MESSAGE_LENGTH];

    const bool saved = origin ? places.setOrigin(chosen.position, PROVIDED, WAYPOINT_COLLECTION, chosen.description)
                              : places.setDestination(chosen.position, PROVIDED, WAYPOINT_COLLECTION,
                                                      chosen.description);
    snprintf(text, sizeof(text), "%s\n%s\n%.21s%s", origin ? "Origin:" : "Destination:", chosen.name.buffer,
             chosen.description.buffer, saved ? "" : "\nNOT saved");
    screen.message.show(parent, text, chosen.position);
}
