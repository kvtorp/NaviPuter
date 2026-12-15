#include "stars_ui.h"


static const char *const LIMB_CHOICES[] = { "Lower", "Center", "Upper" };
static const limb_t LIMBS[] = { LIMB_LOWER, LIMB_CENTER, LIMB_UPPER };

LimbInput::LimbInput() {
    question = "Observed limb";
    choices = LIMB_CHOICES;
    count = 3;
}

// The limb is set before the choice leaves, for the wizard reads it as it resumes
bool LimbInput::notifyCharacter(const char c) {
    if (c >= '1' && c <= '3') {
        limb = LIMBS[c - '1'];
    }

    return ChoiceInput::notifyCharacter(c);
}
