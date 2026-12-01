#include "stars_ui.h"


void BodyInput::enter() {
    body = SOLAR_INVALID;
    set = false;

    BodyChooser::enter();
}

void BodyInput::notifyEsc() {
    set = false;
    leave();
}

void BodyInput::bodyChosen(const uint8_t b) {
    body = b;
    set = true;
    leave();
}
