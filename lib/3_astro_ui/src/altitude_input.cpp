#include "stars_ui.h"
#include <angles.h>
#include <logging.h>


void AltitudeInput::enter() {
    invalid = false;

    InputBase::enter();
}

void AltitudeInput::printQuestion() {
    screen.canvas->println("Sextant altitude");
    screen.canvas->println("dd.ddddd or dd'mm.m'");

    if (invalid) {
        screen.canvas->println();
        screen.canvas->println("Not a valid angle");
    }
}

bool AltitudeInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '.' || c == '\'';
}

void AltitudeInput::notifyEnter() {
    double degrees = 0;

    const bool parsed = parse_altitude(keys.text(), &degrees);

    if (!parsed) {
        LOG_ERROR("ER0503", "Altitude did not parse");
        invalid = true;
        keys.clearPrompt();
        draw();
        return;
    }

    altitude = deg2rad(degrees);
    accept();
}
