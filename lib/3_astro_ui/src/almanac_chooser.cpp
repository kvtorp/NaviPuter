#include "stars_ui.h"


// The almanac leaves to where the chooser was opened from
void AlmanacChooser::bodyChosen(const uint8_t body) {
    almanac.setBody(body);
    almanac.open(parent);
}
