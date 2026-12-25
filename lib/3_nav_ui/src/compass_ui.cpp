#include "compass_ui.h"
#include <deviation.h>
#include <headings.h>
#include <persistence.h>
#include <places.h>
#include <angles.h>
#include <logging.h>
#include <math.h>
#include <string.h>

static double wrap(const double degrees) {
    return fmod(fmod(degrees, 360) + 360, 360);
}

// "5 obs, rms 0.4°", or "3 obs, unchecked" when there are no more observations than terms
static void describe_fit(char *text, const size_t size, const deviation_curve_t &curve) {
    if (curve.checked) {
        snprintf(text, size, "%lu obs, rms %.1f°", (unsigned long) curve.observations, curve.rms);
    } else {
        snprintf(text, size, "%lu obs, unchecked", (unsigned long) curve.observations);
    }
}

static const char *const NO_CURVE = "No deviation curve:\nno observation in\nthe compass log in\nuse. Compass > New\ncard entry";


// ************** Deviation at a heading

void DeviationAtHeading::printQuestion() {
    screen.println("Compass heading,");
    screen.println("degrees");
}

// The course as the compass would steer it: less the variation at the origin, and the deviation found by iteration
bool DeviationAtHeading::current(double *value) const {
    const scalar_p course = Persistence.getCourse();
    double variation = 0;
    deviation_curve_t curve;

    const bool known = course.provenance != NOT_SET && variation_at(places.origin(), &variation) &&
                       deviation_curve(&curve);

    if (known) {
        *value = compass_from_magnetic(curve, wrap(course.value - variation));
    }

    return known;
}

void DeviationAtHeading::formatValue(char *text, const size_t size, const double value) const {
    format_heading_in(text, size, value, 'C');
}

void DeviationAtHeading::done() {
    deviation_curve_t curve;

    if (!deviation_curve(&curve)) {
        screen.message.show(parent, NO_CURVE);
        return;
    }

    const double deviation = curve_deviation(curve, input);
    const double magnetic = wrap(input + deviation);
    double variation = 0;
    const bool varied = variation_at(places.origin(), &variation);
    char compassText[16];
    char deviationText[16];
    char magneticText[16];
    char variationText[24];
    char trueText[16];
    char fit[24];
    char text[MESSAGE_LENGTH];

    format_heading_in(compassText, sizeof(compassText), input, 'C');
    format_deviation(deviationText, sizeof(deviationText), deviation);
    format_heading_in(magneticText, sizeof(magneticText), magnetic, 'M');
    format_variation(variationText, sizeof(variationText), places.origin());
    format_bearing(trueText, sizeof(trueText), magnetic + variation);
    describe_fit(fit, sizeof(fit), curve);

    snprintf(text, sizeof(text), "Compass   %s\nDeviation %s\nMagnetic  %s\nVariation %s\nTrue      %s\n%s",
             compassText, deviationText, magneticText, variationText, varied ? trueText : "unknown", fit);
    screen.message.show(parent, text);
}


// ************** The curve

void DeviationCurveView::enter() {
    deviation_curve_t curve;
    const bool found = deviation_curve(&curve);

    screen.clearScreen();

    if (!found) {
        screen.print(NO_CURVE);
        screen.update();
        return;
    }

    const double *k = curve.coefficients;
    screen.println("Deviation curve");
    screen.printf("%lu obs, %u term%s\n", (unsigned long) curve.observations, (unsigned) curve.terms,
                  curve.terms == 1 ? "" : "s");
    screen.printf("A %+.1f B %+.1f\n", k[0], k[1]);
    screen.printf("C %+.1f D %+.1f\n", k[2], k[3]);
    screen.printf("E %+.1f\n", k[4]);

    if (curve.checked) {
        screen.printf("rms %.1f max %.1f", curve.rms, curve.largest);
    } else {
        screen.print("Unchecked: no more\nobs than terms");
    }

    screen.update();
}


// ************** The observations

static void observation_line(char *text, const size_t size, const compass_observation_t &observation) {
    char compass[16];
    char deviation[16];
    format_heading_in(compass, sizeof(compass), observation.compass, 'C');
    format_deviation(deviation, sizeof(deviation), observation_deviation(observation));
    snprintf(text, size, "%s %s%s", compass, deviation, observation.kind == COMPASS_CARD ? "" : " *");
}

void CompassList::enter() {
    const bool opened = compassLog.begin();
    const uint32_t count = opened ? compassLog.count() : 0;
    compassLog.end();

    // The window stays where it was, unless observations have gone from under it
    first = first < count ? first : 0;
    draw();
}

void CompassList::draw() {
    char line[32];
    compass_observation_t observation;

    screen.clearScreen();

    // One open for the whole window
    const bool opened = compassLog.begin();
    const uint32_t count = opened ? compassLog.count() : 0;

    if (count == 0) {
        screen.print(opened ? "No observations:\nCompass > New card\nentry" : "The compass log\ncannot be read");
    }

    for (uint32_t i = 0; i < SCREEN_LINES && first + i < count; i++) {
        const bool read = compassLog.get(first + i, &observation);

        if (!read) {
            screen.println("Read failed");
            continue;
        }

        observation_line(line, sizeof(line), observation);
        screen.printf("%c%s%s\n", choice_key(i), observation.used ? ": " : ":x", line);
    }

    compassLog.end();
    screen.update();
}

bool CompassList::notifyCharacter(const char c) {
    const bool opened = compassLog.begin();
    const uint32_t count = opened ? compassLog.count() : 0;
    const int32_t line = choice_index(c);
    compass_observation_t observation;

    const bool chosen = line >= 0 && (uint32_t) line < SCREEN_LINES && first + (uint32_t) line < count &&
                        compassLog.get(first + (uint32_t) line, &observation);
    compassLog.end();

    if (scroll_list(c, &first, SCREEN_LINES, count)) {
        draw();
        return false;
    }

    if (chosen) {
        detail.setObservation(observation);
        detail.open(this);
    }

    return false;
}

void CompassDetail::enter() {
    char compass[16];
    char deviation[16];
    char variation[24];

    format_heading_in(compass, sizeof(compass), observation.compass, 'C');
    format_deviation(deviation, sizeof(deviation), observation_deviation(observation));

    screen.clearScreen();
    screen.println(observation.kind == COMPASS_CARD ? "Deviation card entry" : "A body steered for");
    screen.printf("Compass   %s\n", compass);
    screen.printf("Deviation %s\n", deviation);

    if (observation.kind == COMPASS_BODY) {
        format_deviation(variation, sizeof(variation), observation.variation);
        screen.printf("Variation %s\n", variation);
    }

    screen.println(observation.used ? "In the curve" : "Left out of the curve");
    screen.println();
    screen.printf("1 %s W Delete", observation.used ? "Leave out" : "Take in");
    screen.update();
}

// 1 and W alone; anything else is ignored, so that a stray key does not leave or delete
bool CompassDetail::notifyCharacter(const char c) {
    if (c == '1') {
        const bool changed = compassLog.begin() && compassLog.setUsed(observation.slot, !observation.used);
        compassLog.end();

        if (!changed) {
            LOG_ERROR("ER0803", "Compass log: observation %lu could not be changed", (unsigned long) observation.slot);
            screen.message.show(parent, "Observation\nNOT changed");
            return false;
        }

        observation.used = !observation.used;
        enter();
        return false;
    }

    if (c != 'w' && c != 'W') {
        return false;
    }

    char compass[16];
    format_heading_in(compass, sizeof(compass), observation.compass, 'C');
    snprintf(question, sizeof(question), "Delete the entry\nat %s?", compass);
    confirm.question = question;
    confirm.keepLabel = "Keep";
    confirm.goLabel = "Delete";
    confirming = true;
    confirm.open(this);
    return false;
}

void CompassDetail::resume() {
    if (!confirming) {
        enter();
        return;
    }

    confirming = false;

    if (!confirm.set || !confirm.goAhead) {
        enter();
        return;
    }

    const bool removed = compassLog.begin() && compassLog.remove(observation.slot);
    compassLog.end();

    if (!removed) {
        LOG_ERROR("ER0804", "Compass log: observation %lu could not be deleted", (unsigned long) observation.slot);
    }

    screen.message.show(parent, removed ? "Entry deleted" : "Entry NOT deleted");
}


// ************** A deviation card's entry

void CardHeadingWizard::printQuestion() {
    screen.println("Compass heading,");
    screen.println("degrees, as the card");
}

void CardHeadingWizard::formatValue(char *text, const size_t size, const double value) const {
    format_heading_in(text, size, value, 'C');
}

void CardHeadingWizard::done() {
    entry->heading = input;
    entry->headingSet = true;
    leave();
}

bool CardDeviationWizard::notifyCharacter(const char c) {
    return ScalarWizard::notifyCharacter(c) || (c == '-' && keys.text()[0] == 0);
}

void CardDeviationWizard::printQuestion() {
    char heading[16];
    format_heading_in(heading, sizeof(heading), entry->heading, 'C');
    screen.printf("Deviation at %s,\n", heading);
    screen.println("degrees, East +,");
    screen.println("West - first");
}

void CardDeviationWizard::formatValue(char *text, const size_t size, const double value) const {
    format_deviation(text, size, value);
}

void CardDeviationWizard::done() {
    entry->deviation = input;
    entry->deviationSet = true;
    leave();
}

void CardEntryResult::enter() {
    compass_observation_t observation;
    observation.kind = COMPASS_CARD;
    observation.compass = entry->heading;
    observation.reference = wrap(entry->heading + entry->deviation);

    const bool added = compassLog.begin() && compassLog.add(&observation);
    compassLog.end();

    if (!added) {
        LOG_ERROR("ER0805", "Compass log: the card's entry at %.1f could not be added", entry->heading);
        screen.message.show(parent, "Entry NOT added");
        return;
    }

    deviation_curve_t curve;
    char compass[16];
    char deviation[16];
    char fit[24] = "";
    char text[MESSAGE_LENGTH];

    format_heading_in(compass, sizeof(compass), entry->heading, 'C');
    format_deviation(deviation, sizeof(deviation), entry->deviation);
    const bool curved = deviation_curve(&curve);

    if (curved) {
        describe_fit(fit, sizeof(fit), curve);
    }

    if (curved) {
        snprintf(text, sizeof(text), "Entry added\n%s %s\nThe curve now:\n%s\n%u term%s", compass, deviation, fit,
                 (unsigned) curve.terms, curve.terms == 1 ? "" : "s");
    } else {
        snprintf(text, sizeof(text), "Entry added\n%s %s\nNo curve yet", compass, deviation);
    }
    screen.message.show(parent, text);
}

void CardEntryWizard::enter() {
    entry = card_entry_t();
    state = HEADING;
    headingWizard.open(this);
}

void CardEntryWizard::resume() {
    if (state == HEADING && entry.headingSet) {
        state = DEVIATION;
        deviationWizard.open(this);
        return;
    }

    if (state == DEVIATION && entry.deviationSet) {
        result.open(parent);
        return;
    }

    // Esc at either step: nothing added
    leave();
}


// ************** Clear

bool ClearCompassLog::ask(char *text, const size_t size) {
    const bool opened = compassLog.begin();
    const uint32_t count = opened ? compassLog.count() : 0;
    compassLog.end();

    if (count == 0) {
        snprintf(text, size, "The compass log is\nempty");
        return false;
    }

    snprintf(text, size, "Clear the compass\nlog, %lu observation%s?", (unsigned long) count, count == 1 ? "" : "s");
    return true;
}

void ClearCompassLog::act() {
    const bool cleared = compassLog.begin() && compassLog.clear();
    compassLog.end();

    screen.message.show(parent, cleared ? "Compass log cleared" : "Compass log could\nnot be cleared");
}
