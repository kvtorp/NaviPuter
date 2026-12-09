#include "stars_ui.h"
#include <body_index.h>
#include <ephemeris_files.h>


void BodyChooser::enter() {
    input = {};
    found = BodyIndex.lookup(input);
    idle = idleText[0] != 0;
    draw();
}

bool BodyChooser::leaveIdle() {
    if (!idle) {
        return false;
    }

    idle = false;
    draw();
    return true;
}

bool BodyChooser::notifyCharacter(char c) {
    // From the idle text, only a letter starts the search
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');

    if ((idle && !letter) || input.length >= FILE_STRING_LENGTH || !Index::isLegalCharacter(c)) {
        leaveIdle();
        return false;
    }

    idle = false;

    input.buffer[input.length] = Index::getIndexEdge(c);
    input.length++;
    found = BodyIndex.lookup(input);
    draw();

    return true;
}

void BodyChooser::draw() {
    screen.clearScreen();

    if (idle) {
        screen.print(idleText);
        screen.update();
        return;
    }

    if (found.count == 0) {
        screen.println("No matches");
    }
    for (int i = 0; i < found.count; i++) {
        screen.println(starNames.getName(found.results[i]).buffer);
    }
    screen.update();
}

void BodyChooser::notifyTab() {
    if (leaveIdle()) {
        return;
    }

    // Spool forward to the first vertex with a number of edges different from one
    // Autocompletes either to what is being written, or to the first choice of letter
    // Eg V - tab gives VE as VEnus and VEga are the two options
    file_string in;
    strncpy(in.buffer, keys.text(), FILE_STRING_LENGTH);

    BodyIndex.autocomplete(&in);

    keys.setText(in.buffer);

    input = {};

    for (int i = 0; i < FILE_STRING_LENGTH && in.buffer[i] != 0; i++) {
        if (Index::isLegalCharacter(in.buffer[i])) {
            input.buffer[input.length] = Index::getIndexEdge(in.buffer[i]);
            input.length++;
        }
    }

    found = BodyIndex.lookup(input);

    draw();
}

void BodyChooser::notifyDel() {
    // Nothing typed, nothing to take back
    if (leaveIdle() || input.length == 0) {
        return;
    }

    input.length--;
    found = BodyIndex.lookup(input);
    draw();
}

// Nothing typed takes no body: the first of all is only first by the alphabet
void BodyChooser::notifyEnter() {
    if (leaveIdle() || input.length == 0 || found.count == 0) {
        return;
    }

    bodyChosen(found.results[0]);
}
