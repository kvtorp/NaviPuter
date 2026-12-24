#include "stars_ui.h"
#include <angles.h>
#include <logging.h>
#include <persistence.h>
#include <math.h>

// Degrees: a reading on the horizon this far from 0 either way is an index error; farther, a typo
static constexpr double FARTHEST_INDEX = 10;

static constexpr double ARCMINUTES = 60;

void describe_index_correction(char *text, const size_t size, const double correction) {
    const double minutes = fabs(rad2deg(correction)) * ARCMINUTES;

    if (minutes < 0.05) {
        snprintf(text, size, "No index error:\nthe horizon reads 0");
        return;
    }

    // Reading high: the correction takes off; reading low: it adds
    snprintf(text, size, "Reads %.1f' %s\n%.1f' %s\nevery reading", minutes, correction < 0 ? "high" : "low",
             minutes, correction < 0 ? "taken off" : "added to");
}

void IndexErrorWizard::enter() {
    char described[64];
    describe_index_correction(described, sizeof(described), Persistence.getIndexCorrection());
    snprintf(currentText, sizeof(currentText), "%s\nOn the horizon,", described);

    readingInput.context = currentText;
    readingInput.label = "the sextant reads";
    readingInput.highest = 360;
    readingInput.open(this);
}

// The reading on the horizon is the index error, the correction its opposite: near 360, it reads under 0
void IndexErrorWizard::resume() {
    if (!readingInput.set) {
        leave();
        return;
    }

    const double reading = rad2deg(readingInput.altitude);
    const double error = reading > 180 ? reading - 360 : reading;

    if (fabs(error) > FARTHEST_INDEX) {
        LOG_ERROR("ER0560", "Index error: a reading of %.2f on the horizon is not near 0", reading);
        screen.message.show(parent, "Not near 0: on the\nhorizon a sextant\nreads near 0, or\njust under 360\n\n"
                            "NOT set");
        return;
    }

    const double correction = deg2rad(-error);
    Persistence.setIndexCorrection(correction);
    LOG_STATUS("Index correction set to %.1f' from a reading of %s", rad2deg(correction) * ARCMINUTES,
               readingInput.typed);

    const bool saved = save_persistence();
    char described[64];
    char message[MESSAGE_LENGTH];
    describe_index_correction(described, sizeof(described), correction);
    snprintf(message, sizeof(message), "Index error set\n%s%s", described, saved ? "" : "\nNOT saved");
    screen.message.show(parent, message);
}
