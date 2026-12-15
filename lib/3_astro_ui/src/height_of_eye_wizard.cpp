#include "stars_ui.h"
#include <logging.h>
#include <persistence.h>


void HeightOfEyeWizard::printQuestion() {
    screen.println("Height of eye, m");
    screen.println("For new observations");
}

bool HeightOfEyeWizard::current(double *value) const {
    *value = Persistence.getHeightOfEye();
    return true;
}

void HeightOfEyeWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.1f m", value);
}

// The range the sight reduction accepts, checked by the wizard
void HeightOfEyeWizard::done() {
    char message[MESSAGE_LENGTH];

    Persistence.setHeightOfEye(input);
    LOG_STATUS("Height of eye set to %.2f m", input);

    const bool saved = save_persistence();
    snprintf(message, sizeof(message), "Height of eye set\n%.1f m%s", input, saved ? "" : "\nnot saved");
    screen.message.show(parent, message);
}
