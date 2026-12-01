#include "stars_ui.h"
#include <astro_logging.h>
#include <device_clock.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <observation_files.h>
#include <persistence.h>
#include <stars_calc.h>


void ObservationWizard::enter() {
    state = BODY_ASKED;
    bodyInput.open(this);
}

void ObservationWizard::resume() {
    switch (state) {
        case BODY_ASKED:
            if (!bodyInput.set) {
                leave();
                return;
            }

            if (bodyInput.body == SOLAR_SUN || bodyInput.body == SOLAR_MOON) {
                state = LIMB_ASKED;
                limbInput.open(this);
                return;
            }

            limbInput.limb = LIMB_CENTER;
            askAltitude();
            return;

        case LIMB_ASKED:
            if (!limbInput.set) {
                leave();
                return;
            }

            askAltitude();
            return;

        case ALTITUDE_ASKED:
            if (!altitudeInput.set) {
                leave();
                return;
            }

            process();
            return;
    }
}

void ObservationWizard::askAltitude() {
    state = ALTITUDE_ASKED;
    altitudeInput.open(this);
}

void ObservationWizard::process() {
    wrapProcess();

    screen.message.show(parent, resultMessage);
}

void ObservationWizard::wrapProcess() {
    observation = observation_t{};

    // Index correction is zero for now; height of eye is the setting, kept with the observation
    step0_set_measurements(
        &observation,
        bodyInput.body, get_now(), altitudeInput.altitude, limbInput.limb,
        0, Persistence.getHeightOfEye());

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    if (observation.state != observation_t::COMPLETE) {
        LOG_ERROR("ER0504", "Sight reduction failed");
        snprintf(resultMessage, sizeof(resultMessage), "Sight reduction failed\nNot saved");
        return;
    }

    serial_dump_observation(observation);

    uint32_t number = 0;

    const bool added = observationList.addObservation(&observation, &number);

    if (!added) {
        LOG_ERROR("ER0505", "Observation could not be saved");
        snprintf(resultMessage, sizeof(resultMessage), "Sight reduced, but\ncould not be saved");
        return;
    }

    snprintf(resultMessage, sizeof(resultMessage), "Observation %lu saved\n%s",
             (unsigned long) number + 1, starNames.getName(bodyInput.body).buffer);
}
