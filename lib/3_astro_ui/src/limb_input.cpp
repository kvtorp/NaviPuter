#include "stars_ui.h"


void LimbInput::printQuestion() {
    if (context[0] != '\0') {
        screen.println(context);
    }

    screen.println("Observed limb");
    screen.println("1: Lower");
    screen.println("2: Center");
    screen.println("3: Upper");
}

bool LimbInput::notifyCharacter(const char c) {
    if (skipKey(c)) {
        return false;
    }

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
