#include "stars_ui.h"


void LimbInput::printQuestion() {
    screen.canvas->println("Observed limb");
    screen.canvas->println("1: Lower");
    screen.canvas->println("2: Center");
    screen.canvas->println("3: Upper");
}

bool LimbInput::notifyCharacter(const char c) {
    switch (c) {
        case '1':
            limb = LIMB_LOWER;
            break;
        case '2':
            limb = LIMB_CENTER;
            break;
        case '3':
            limb = LIMB_UPPER;
            break;
        default:
            return false;
    }

    accept();

    return false;
}
