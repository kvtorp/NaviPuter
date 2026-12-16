#include "device_ui.h"
#include <logging.h>
#include <persistence.h>


void apply_night_mode() {
    screen.setBrightness(Persistence.getDayBrightness(), Persistence.getNightBrightness());
    screen.setNight(Persistence.getNight());
}

void set_night_mode(const bool night) {
    screen.setNight(night);
    Persistence.setNight(night);
    const bool saved = save_persistence();

    if (!saved) {
        LOG_ERROR("ER0902", "The night mode could not be saved");
    }

    LOG_STATUS("Screen set to %s", night ? "night" : "day");
}

void step_backlight(const int32_t step) {
    const uint8_t level = screen.stepBrightness(step);

    if (screen.isNight()) {
        Persistence.setNightBrightness(level);
    } else {
        Persistence.setDayBrightness(level);
    }

    const bool saved = save_persistence();

    if (!saved) {
        LOG_ERROR("ER0903", "The backlight could not be saved");
    }

    LOG_STATUS("Backlight %s: %u of 255", screen.isNight() ? "at night" : "by day", (unsigned) level);
}

void NightChoice::enter() {
    draw();
}

void NightChoice::draw() {
    screen.clearScreen();
    screen.printf("Screen: %s, light %u\n", screen.isNight() ? "night" : "day", (unsigned) screen.brightness());
    screen.println("1: Day");
    screen.println("2: Night");
    screen.println("- and =: backlight");
    screen.println();
    screen.println("On the start screen:");
    screen.print("Esc, - and = as well");
    screen.update();
}

bool NightChoice::notifyCharacter(const char c) {
    const int32_t step = c == '=' ? 1 : c == '-' ? -1 : 0;

    if (step != 0) {
        step_backlight(step);
        draw();
        return false;
    }

    const bool chosen = c == '1' || c == '2';

    if (!chosen) {
        return false;
    }

    set_night_mode(c == '2');
    // Laid out again, as setNight asks: the prompt and the frame in the new colours
    screen.restoreLayout();
    draw();
    return false;
}
