#include "stars_ui.h"
#include <logging.h>
#include <persistence.h>


void ShapeRatioWizard::printQuestion() {
    screen.println("Shape ratio threshold");
    screen.printf("Default %.1f\n", DEFAULT_SHAPE_RATIO_THRESHOLD);
    screen.println("CEP75/CEP50 above it:");
    screen.println("heavy tail");
}

bool ShapeRatioWizard::current(double *value) const {
    *value = Persistence.getShapeRatioThreshold();
    return true;
}

void ShapeRatioWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.2f", value);
}

// CEP75 is never below CEP50, so a threshold below 1 would call every fix heavy tailed: the wizard keeps it from 1
void ShapeRatioWizard::done() {
    char message[MESSAGE_LENGTH];

    Persistence.setShapeRatioThreshold(input);
    LOG_STATUS("Shape ratio threshold set to %.3f", input);

    const bool saved = save_persistence();
    snprintf(message, sizeof(message), "Shape ratio set\n%.2f%s", input, saved ? "" : "\nNOT saved");
    screen.message.show(parent, message);
}
