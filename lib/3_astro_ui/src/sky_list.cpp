#include "stars_ui.h"
#include <angles.h>
#include <ephemeris_files.h>
#include <observation_plan.h>
#include <persistence.h>

// Under the time and the heading, a body a line
static constexpr uint32_t SKY_WINDOW = SCREEN_LINES - 2;

void SkyList::enter() {
    first = 0;
    count = 0;

    const bool opened = observationPlan.begin();
    situation = opened ? observationPlan.situation() : plan_situation_t();
    observationPlan.end();

    if (!situation.known) {
        screen.message.show(parent, opened ? "The plan has no\ntime and place" : "No plan\nMake one in New");
        return;
    }

    if (!hold_page_memory(skyBodies, SKY_MAX_BODIES, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    screen.clearScreen();
    screen.println("Placing the bodies...");
    screen.update();

    count = list_bodies_above_horizon(situation, Persistence.getHeightOfEye(), skyBodies.get(), SKY_MAX_BODIES);
    draw();
}

bool SkyList::notifyCharacter(const char c) {
    if (scroll_list(c, &first, SKY_WINDOW, count)) {
        draw();
    }

    return false;
}

// The time and the count, the heading, then the bodies
void SkyList::released() {
    skyBodies.reset();
}

void SkyList::draw() {
    screen.clearScreen();
    screen.printf("%02lu:%02lu %lu above horizon\n", (unsigned long) situation.time.hour,
                  (unsigned long) situation.time.minute, (unsigned long) count);
    screen.printf("%-12.12s Alt  Az\n", situation.placeName.buffer);

    for (uint32_t n = first; n < first + SKY_WINDOW && n < count; n++) {
        screen.printf("%-12.12s %3.0f %3.0f\n", starNames.getName(skyBodies[n].body).buffer,
                      rad2deg(skyBodies[n].altitude), whole_azimuth(skyBodies[n].azimuth));
    }

    screen.update();
}
