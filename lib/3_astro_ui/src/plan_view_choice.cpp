#include "stars_ui.h"
#include <logging.h>
#include <persistence.h>

static const char *plan_view_name(const plan_view_t view) {
    return view == PLAN_VIEW_PLANISPHERE ? "planisphere" : "list";
}

void PlanViewChoice::enter() {
    draw();
}

void PlanViewChoice::draw() {
    screen.clearScreen();
    screen.printf("Execute as %s\n", plan_view_name(Persistence.getPlanView()));
    screen.println("1 List");
    screen.println("2 Planisphere");
    screen.println();
    screen.println("The list where the");
    screen.print("plan has no time");
    screen.update();
}

bool PlanViewChoice::notifyCharacter(const char c) {
    const bool chosen = c >= '1' && c < '1' + PLAN_VIEWS;

    if (!chosen) {
        leave();
        return false;
    }

    const plan_view_t view = (plan_view_t) (c - '1');
    Persistence.setPlanView(view);
    const bool saved = save_persistence();

    if (!saved) {
        LOG_ERROR("ER0552", "The plan view could not be saved");
    }

    LOG_STATUS("Plans executed as the %s", plan_view_name(view));
    draw();
    return false;
}
