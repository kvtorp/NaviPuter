#include "stars_ui.h"
#include <ephemeris_files.h>
#include <logging.h>
#include <observation_files.h>


void ListObservations::enter() {
    // The window stays where it was, unless observations have gone from under it
    first = first < observationList.getObservationCount() ? first : 0;

    draw();
}

bool ListObservations::notifyCharacter(const char c) {
    const uint32_t count = observationList.getObservationCount();

    switch (c) {
        case ';':
            first = first >= LIST_WINDOW ? first - LIST_WINDOW : 0;
            break;
        case '.':
            first = first + LIST_WINDOW < count ? first + LIST_WINDOW : first;
            break;
        default:
            // A line number opens that observation
            if (c >= '1' && c < '1' + (char) LIST_WINDOW) {
                open(first + (c - '1'));
            }
            return false;
    }

    draw();

    return false;
}

void ListObservations::open(const uint32_t index) {
    if (index >= observationList.getObservationCount()) {
        // No observation on that line
        return;
    }

    const bool fetched = observationList.getObservation(index, &observation);

    if (!fetched) {
        LOG_ERROR("ER0519", "Observation %lu could not be read for showing", (unsigned long) (index + 1));
        return;
    }

    detail.setObservation(index, &observation);
    detail.open(this);
}

void ListObservations::draw() {
    screen.clearScreen();

    // One open for the whole window, rather than one per observation
    observationList.begin();
    wrapDraw();
    observationList.end();

    screen.update();
}

void ListObservations::wrapDraw() {
    const uint32_t count = observationList.getObservationCount();

    if (count == 0) {
        screen.canvas->println("No observations");
        return;
    }

    for (uint32_t i = 0; i < LIST_WINDOW && first + i < count; i++) {
        const bool fetched = observationList.getObservation(first + i, &observation);

        if (!fetched) {
            LOG_ERROR("ER0506", "Observation could not be read for listing");
            screen.canvas->println("Read failed");
            return;
        }

        screen.canvas->print(i + 1);
        // The space after the colon carries the marker: ! for an observation found inaccurate, x for one excluded
        const char *marker =
            observation.state == observation_t::INACCURATE ? ":!" :
            observation.state == observation_t::SUSPECT ? ":?" :
            observation.state == observation_t::EXCLUDED ? ":x" : ": ";
        screen.canvas->print(marker);
        screen.canvas->println(starNames.getName(observation.step0.body).buffer);
    }
}
