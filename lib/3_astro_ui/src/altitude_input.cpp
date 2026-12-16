#include "stars_ui.h"
#include <angles.h>
#include <logging.h>


void AltitudeInput::enter() {
    invalid = false;

    InputBase::enter();
}

void AltitudeInput::printQuestion() {
    if (context[0] != '\0') {
        screen.println(context);
    }

    screen.println("Sextant altitude");
    screen.println("dd.ddddd or dd'mm.m'");

    if (invalid) {
        screen.println();
        screen.println("Not a valid angle");
    }
}

bool AltitudeInput::notifyCharacter(const char c) {
    if (skipKey(c)) {
        return false;
    }

    return (c >= '0' && c <= '9') || c == '.' || c == '\'';
}

void AltitudeInput::notifyEnter() {
    // No value shown, so an empty Enter does nothing (ui-consistency.md, point 4): an Enter after a time that took
    // itself lands here
    if (keys.text()[0] == '\0') {
        return;
    }

    double degrees = 0;

    const bool parsed = parse_altitude(keys.text(), &degrees);

    if (!parsed) {
        LOG_ERROR("ER0503", "Altitude did not parse");
        invalid = true;
        keys.clearPrompt();
        draw();
        return;
    }

    // A sextant's arc reads to some 120°, as the sight reduction takes it
    if (degrees > 120) {
        LOG_ERROR("ER0555", "Altitude %.2f is past a sextant's arc", degrees);
        invalid = true;
        keys.clearPrompt();
        draw();
        return;
    }

    altitude = deg2rad(degrees);
    strncpy(typed, keys.text(), INPUT_MAX_LENGTH);
    typed[INPUT_MAX_LENGTH] = '\0';
    accept();
}
