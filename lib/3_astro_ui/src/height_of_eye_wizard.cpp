#include "stars_ui.h"
#include <logging.h>
#include <persistence.h>


void HeightOfEyeWizard::printQuestion() {
    screen.canvas->println("Height of eye, m");
    screen.canvas->printf("Now %.1f m\n", Persistence.getHeightOfEye());
    screen.canvas->println("For new observations");
}


void HeightOfEyeWizard::done() {
    // The range the sight reduction accepts
    if (!(input >= 0 && input < 20000)) {
        screen.message.show(parent, "Not a height of eye\n0 to 20000 m");
        return;
    }

    Persistence.setHeightOfEye(input);
    LOG_STATUS("Height of eye set to %.2f m", input);

    const bool saved = save_persistence();
    screen.message.show(parent, saved ? "Height of eye set" : "Height of eye\nnot saved");
}
