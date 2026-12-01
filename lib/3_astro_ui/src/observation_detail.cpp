#include "stars_ui.h"
#include <angles.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <observation_files.h>


// Prints an angle in degrees as d°mm.m', rounded to a tenth of a minute
static void print_angle(const char *label, const double degrees) {
    const long tenths = lround(fabs(degrees) * 600.0);

    screen.canvas->printf("%s%s%ld°%02ld.%ld'\n", label, degrees < 0 ? "-" : "", tenths / 600, (tenths / 10) % 60,
                          tenths % 10);
}

void ObservationDetail::setObservation(const uint32_t n, const observation_t *shown) {
    number = n;
    observation = shown;
}

void ObservationDetail::enter() {
    screen.clearScreen();
    screen.canvas->println(starNames.getName(observation->step0.body).buffer);

    const timepoint_t &time = observation->step0.timepoint;
    screen.canvas->printf("%04lu-%02lu-%02lu %02lu:%02lu:%02lu\n", (unsigned long) time.year,
                          (unsigned long) time.month, (unsigned long) time.day, (unsigned long) time.hour,
                          (unsigned long) time.minute, (unsigned long) time.second);
    print_angle("Altitude ", rad2deg(observation->step0.rawSight));

    // Known once the observation has been reduced at a location by a calculation
    const Vector3D &location = observation->step0.observerLocation;
    const double azimuth = observation->step1.almanac.step0.trueAzimuth;
    const bool azimuthKnown = (location.x != 0 || location.y != 0 || location.z != 0) && !isnan(azimuth);

    if (azimuthKnown) {
        print_angle("Azimuth  ", rad2deg(azimuth));
    } else {
        screen.canvas->println("Azimuth unknown");
    }

    const char *verdict =
        observation->state == observation_t::INACCURATE ? "Inaccurate: not used" :
        observation->state == observation_t::SUSPECT ? "Suspect: sight is off" :
        observation->state == observation_t::ERROR ? "Could not be reduced" :
        observation->state == observation_t::EXCLUDED ? "Excluded: not used" : "";
    // Room for six lines: the verdict line, empty for a sight in good standing, keeps the prompt apart
    screen.canvas->println(verdict);
    screen.canvas->println(prompt());
    screen.update();
}

const char *ObservationDetail::prompt() const {
    return "1: Back  0: Delete";
}

void ObservationDetail::act() {
    remove();
}

bool ObservationDetail::notifyCharacter(const char c) {
    switch (c) {
        case '1':
            leave();
            break;
        case '0':
            act();
            break;
        default:
            // Anything else is ignored, so that a stray key does not leave or delete
            break;
    }

    return false;
}

void ObservationDetail::remove() {
    screen.message.show(parent, wrapRemove());
}

const char *ObservationDetail::wrapRemove() {
    const bool deleted = observationList.deleteObservation(number);

    if (!deleted) {
        LOG_ERROR("ER0518", "Observation %lu could not be deleted", (unsigned long) (number + 1));
        return "Could not delete\nobservation";
    }

    // Intercepts refer to observations by number, which a delete shifts: they go, and come back on Calculate
    const bool cleared = interceptList.clear();

    if (!cleared) {
        LOG_ERROR("ER0520", "Intercepts could not be cleared after a delete");
        return "Observation deleted\nIntercepts not cleared";
    }

    LOG_STATUS("Observation %lu deleted", (unsigned long) (number + 1));

    return "Observation deleted";
}
