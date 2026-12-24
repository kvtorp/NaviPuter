#include "stars_ui.h"
#include <calendar.h>
#include <angles.h>
#include <astro_logging.h>
#include <device_clock.h>
#include <ephemeris_files.h>
#include <logging.h>
#include <observation_files.h>
#include <persistence.h>
#include <stars_calc.h>


static const char *limb_name(const limb_t limb) {
    return limb == LIMB_LOWER ? ", lower limb" : limb == LIMB_UPPER ? ", upper limb" : "";
}

// Why a sight could not be reduced, and what the navigator can do about it; lines that fit the screen
static const char *reduction_failure_text(const observation_t &observation) {
    const uint8_t reason = observation.step1.almanac.reason;

    switch (observation.failure) {
        case observation_t::IMPLAUSIBLE_ENTRY:
            return "A value typed is\nout of range";
        case observation_t::TOO_LOW:
            return "Under 1° above the\nhorizon, after dip:\nrefraction not known";
        case observation_t::RUN_REACHES_POLE:
            return "The run reaches\na pole";
        case observation_t::NO_ALMANAC:
            return reason == almanac_t::OUT_OF_SPAN ? "Date outside the\nalmanac data: check\nAlmanac > Set date" :
                   reason == almanac_t::DAMAGED ? "Almanac data damaged\nin every copy: see\nHealth > File check" :
                   reason == almanac_t::BAD_BODY ? "Unknown body" : "No almanac";
        default:
            return "Cause not known";
    }
}

void ObservationWizard::enter() {
    savedText[0] = '\0';
    askBody();
}

void ObservationWizard::askBody() {
    state = BODY_ASKED;
    bodyInput.showUntilTyped(savedText);
    bodyInput.open(this);
}

void ObservationWizard::bodyTaken(const uint8_t taken) {
    body = taken;

    if (body == SOLAR_SUN || body == SOLAR_MOON) {
        state = LIMB_ASKED;
        snprintf(limbText, sizeof(limbText), "%s%s", stepText, starNames.getName(body).buffer);
        limbInput.context = limbText;
        limbInput.open(this);
        return;
    }

    limbInput.limb = LIMB_CENTER;
    askTime();
}

void ObservationWizard::askTime() {
    state = TIME_ASKED;
    snprintf(bodyText, sizeof(bodyText), "%s%s", starNames.getName(body).buffer, limb_name(limbInput.limb));
    snprintf(timeText, sizeof(timeText), "%s%s", stepText, bodyText);
    timeInput.reference = get_now();
    timeInput.context = timeText;
    timeInput.open(this);
}

// Esc at any step goes back to the menu; a skipped step, to the next body
void ObservationWizard::resume() {
    switch (state) {
        case BODY_ASKED:
            if (!bodyInput.set) {
                leave();
                return;
            }

            bodyTaken(bodyInput.body);
            return;

        case LIMB_ASKED:
            if (limbInput.skipped) {
                bodySkipped();
                return;
            }

            if (!limbInput.set) {
                leave();
                return;
            }

            askTime();
            return;

        case TIME_ASKED:
            if (timeInput.skipped) {
                bodySkipped();
                return;
            }

            if (!timeInput.set) {
                leave();
                return;
            }

            askAltitude();
            return;

        case ALTITUDE_ASKED:
            if (altitudeInput.skipped) {
                bodySkipped();
                return;
            }

            if (!altitudeInput.set) {
                leave();
                return;
            }

            process();
            return;
    }
}

// The time on the device clock, on the next date past midnight UTC; the date shown with it, so that is seen
void ObservationWizard::askAltitude() {
    bool nextDay = false;
    timepoint_t sightTime = time_of_day_after(get_now(), timeInput.hour(), timeInput.minute(), timeInput.second(),
                                              &nextDay);

    // Past midnight, as 25:10: the days after
    sightTime.day += timeInput.days();
    nextDay = nextDay || timeInput.days() > 0;
    normalise_date(&sightTime.year, &sightTime.month, &sightTime.day);
    set_now(sightTime);

    if (nextDay) {
        LOG_STATUS("Past midnight UTC: the date is now %04lu-%02lu-%02lu", (unsigned long) sightTime.year,
                   (unsigned long) sightTime.month, (unsigned long) sightTime.day);
    }

    snprintf(sightText, sizeof(sightText), "%s%s\n%04lu-%02lu-%02lu %02lu:%02lu:%02lu%s", stepText, bodyText,
             (unsigned long) sightTime.year, (unsigned long) sightTime.month, (unsigned long) sightTime.day,
             (unsigned long) sightTime.hour, (unsigned long) sightTime.minute, (unsigned long) sightTime.second,
             nextDay ? "\nThe date moved on" : "");

    state = ALTITUDE_ASKED;
    altitudeInput.context = sightText;
    altitudeInput.open(this);
}

// Saved: the next body, the sight shown until it is typed; not saved: a message, and the menu
void ObservationWizard::process() {
    const bool saved = wrapProcess();

    if (!saved) {
        screen.message.show(parent, resultMessage);
        return;
    }

    sightSaved();
}

bool ObservationWizard::wrapProcess() {
    observation = observation_t{};

    // The index correction and the height of eye are the settings, kept with the observation
    step0_set_measurements(
        &observation,
        body, get_now(), altitudeInput.altitude, limbInput.limb,
        Persistence.getIndexCorrection(), Persistence.getHeightOfEye());

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    if (observation.state != observation_t::COMPLETE) {
        LOG_ERROR("ER0504", "Sight reduction failed, failure %u, almanac reason %u", (unsigned) observation.failure,
                  (unsigned) observation.step1.almanac.reason);
        snprintf(resultMessage, sizeof(resultMessage), "Sight NOT reduced\n%s\n\nNOT saved",
                 reduction_failure_text(observation));
        return false;
    }

    serial_dump_observation(observation);

    uint32_t number = 0;

    const bool added = observationList.addObservation(&observation, &number);

    if (!added) {
        LOG_ERROR("ER0505", "Observation could not be saved");
        snprintf(resultMessage, sizeof(resultMessage), "Sight reduced\nNOT saved");
        return false;
    }

    // As the sextant reads it, however it was typed
    const timepoint_t sightTime = get_now();
    char altitudeText[24];
    format_dm(altitudeText, sizeof(altitudeText), rad2deg(altitudeInput.altitude));
    snprintf(savedText, sizeof(savedText), "Saved %lu\n%s\n%04lu-%02lu-%02lu %02lu:%02lu:%02lu\nAltitude %s\n\n"
             "Next body, or Esc", (unsigned long) number + 1, bodyText, (unsigned long) sightTime.year,
             (unsigned long) sightTime.month, (unsigned long) sightTime.day, (unsigned long) sightTime.hour,
             (unsigned long) sightTime.minute, (unsigned long) sightTime.second, altitudeText);
    LOG_STATUS("Observation %lu saved: %s", (unsigned long) number + 1, bodyText);
    return true;
}
