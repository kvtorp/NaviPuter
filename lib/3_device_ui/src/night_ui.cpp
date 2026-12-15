#include "device_ui.h"
#include <logging.h>
#include <persistence.h>


void apply_night_mode() {
    screen.setNight(Persistence.getNight());
}

void NightChoice::enter() {
    draw();
}

void NightChoice::draw() {
    screen.clearScreen();
    screen.printf("Screen: %s\n", screen.isNight() ? "night" : "day");
    screen.println("1: Day");
    screen.println("2: Night");
    screen.println();
    screen.println("Night: red, dimmed,");
    screen.print("for eyes in the dark");
    screen.update();
}

bool NightChoice::notifyCharacter(const char c) {
    const bool chosen = c == '1' || c == '2';

    if (!chosen) {
        return false;
    }

    const bool night = c == '2';
    screen.setNight(night);
    Persistence.setNight(night);
    const bool saved = save_persistence();

    if (!saved) {
        LOG_ERROR("ER0902", "The night mode could not be saved");
    }

    LOG_STATUS("Screen set to %s", night ? "night" : "day");
    // Laid out again, as setNight asks: the prompt and the frame in the new colours
    screen.restoreLayout();
    draw();
    return false;
}
