#include "stars_ui.h"
#include <logging.h>
#include <persistence.h>


void ShapeRatioWizard::printQuestion() {
    screen.println("Shape ratio threshold");
    screen.printf("Now %.2f, default %.1f\n", Persistence.getShapeRatioThreshold(),
                          DEFAULT_SHAPE_RATIO_THRESHOLD);
    screen.println("CEP75/CEP50 above it:");
    screen.println("heavy tail");
}


void ShapeRatioWizard::done() {
    // CEP75 is never below CEP50, so a threshold below 1 would call every fix heavy tailed
    if (!(input >= 1 && input <= 10)) {
        screen.message.show(parent, "Not a shape ratio\n1 to 10");
        return;
    }

    Persistence.setShapeRatioThreshold(input);
    LOG_STATUS("Shape ratio threshold set to %.3f", input);

    const bool saved = save_persistence();
    screen.message.show(parent, saved ? "Shape ratio set" : "Shape ratio\nnot saved");
}
