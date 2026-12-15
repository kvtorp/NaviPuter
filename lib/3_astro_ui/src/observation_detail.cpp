#include "stars_ui.h"
#include <angles.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <observation_files.h>


// Prints an angle in degrees as d°mm.m', rounded to a tenth of a minute, as the sextant reads it
static void print_angle(const char *label, const double degrees) {
    char text[24];
    format_dm(text, sizeof(text), degrees);
    screen.printf("%s%s\n", label, text);
}

void ObservationDetail::setObservation(const uint32_t n, const observation_t *shown) {
    number = n;
    observation = shown;
}

void ObservationDetail::enter() {
    screen.clearScreen();
    screen.println(starNames.getName(observation->step0.body).buffer);

    const timepoint_t &time = observation->step0.timepoint;
    screen.printf("%04lu-%02lu-%02lu %02lu:%02lu:%02lu\n", (unsigned long) time.year,
                          (unsigned long) time.month, (unsigned long) time.day, (unsigned long) time.hour,
                          (unsigned long) time.minute, (unsigned long) time.second);
    print_angle("Altitude ", rad2deg(observation->step0.rawSight));

    // Known once the observation has been reduced at a location by a calculation
    const Vector3D &location = observation->step0.observerLocation;
    const double azimuth = observation->step1.almanac.step0.trueAzimuth;
    const bool azimuthKnown = (location.x != 0 || location.y != 0 || location.z != 0) && !isnan(azimuth);

    if (azimuthKnown) {
        char bearing[24];
        format_bearing(bearing, sizeof(bearing), rad2deg(azimuth));
        screen.printf("Azimuth  %s\n", bearing);
    } else {
        screen.println("Azimuth unknown");
    }

    const char *verdict =
        observation->state == observation_t::INACCURATE ? "Inaccurate: not used" :
        observation->state == observation_t::SUSPECT ? "Suspect: sight is off" :
        observation->state == observation_t::ERROR ? "Could not be reduced" :
        observation->state == observation_t::EXCLUDED ? "Excluded: not used" : "";
    // Room for six lines: the verdict line, empty for a sight in good standing, keeps the prompt apart
    screen.println(verdict);
    screen.printf("1: %s\n", verb());
    screen.update();
}

// Back from the question: done if 0 answered it, else the observation again
void ObservationDetail::resume() {
    if (!confirming) {
        enter();
        return;
    }

    confirming = false;

    if (!confirm.set || !confirm.goAhead) {
        enter();
        return;
    }

    act();
}

void ObservationDetail::act() {
    remove();
}

// 1 asks; anything else is ignored, so that a stray key does not leave or delete
bool ObservationDetail::notifyCharacter(const char c) {
    if (c != '1') {
        return false;
    }

    const timepoint_t &time = observation->step0.timepoint;
    snprintf(question, sizeof(question), "%s %s\nat %02lu:%02lu:%02lu?", verb(),
             starNames.getName(observation->step0.body).buffer, (unsigned long) time.hour,
             (unsigned long) time.minute, (unsigned long) time.second);
    confirm.question = question;
    confirm.keepLabel = "Keep";
    confirm.goLabel = verb();
    confirming = true;
    confirm.open(this);
    return false;
}

void ObservationDetail::remove() {
    screen.message.show(parent, wrapRemove());
}

const char *ObservationDetail::wrapRemove() {
    const bool deleted = observationList.deleteObservation(number);

    if (!deleted) {
        LOG_ERROR("ER0518", "Observation %lu could not be deleted", (unsigned long) (number + 1));
        return "Observation\nNOT deleted";
    }

    // Intercepts refer to observations by number, which a delete shifts: they go, and come back on Calculate
    const bool cleared = interceptList.clear();

    if (!cleared) {
        LOG_ERROR("ER0520", "Intercepts could not be cleared after a delete");
        return "Observation deleted\nIntercepts NOT cleared";
    }

    LOG_STATUS("Observation %lu deleted", (unsigned long) (number + 1));

    return "Observation deleted";
}
