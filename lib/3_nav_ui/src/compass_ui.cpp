#include "compass_ui.h"
#include <deviation.h>
#include <headings.h>
#include <magnetic_model.h>
#include <persistence.h>
#include <places.h>
#include <angles.h>
#include <geodesy.h>
#include <logging.h>
#include <observation_plan.h>
#include <ephemeris_files.h>
#include <stars_calc.h>
#include <stars_ui.h>
#include <device_clock.h>
#include <calendar.h>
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
    screen.println(note);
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


// ************** Steering by a body

// Under the heading, a body a line
static constexpr uint32_t STEER_WINDOW = SCREEN_LINES - 1;

void SteerByBody::enter() {
    state = CHOOSE;
    first = 0;
    count = 0;

    if (!situation_here_and_now(&situation)) {
        screen.message.show(parent, "No origin\nSet it in Places");
        return;
    }

    if (!hold_page_memory(bodies, SKY_MAX_BODIES, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    screen.clearScreen();
    screen.println("Placing the bodies...");
    screen.update();

    count = list_bodies_above_horizon(situation, Persistence.getHeightOfEye(), bodies.get(), SKY_MAX_BODIES);

    if (count == 0) {
        screen.message.show(parent, "No body above the\nhorizon now at the\norigin");
        return;
    }

    draw();
}

void SteerByBody::released() {
    bodies.reset();
}

void SteerByBody::draw() {
    screen.clearScreen();
    screen.printf("%02lu:%02lu Body     Az Alt\n", (unsigned long) situation.time.hour,
                  (unsigned long) situation.time.minute);

    for (uint32_t i = 0; i < STEER_WINDOW && first + i < count; i++) {
        const planned_body_t &shown = bodies[first + i];
        screen.printf("%c %-10.10s %3.0f %3.0f\n", choice_key(i), starNames.getName(shown.body).buffer,
                      whole_azimuth(shown.azimuth), rad2deg(shown.altitude));
    }

    screen.update();
}

bool SteerByBody::notifyCharacter(const char c) {
    if (state != CHOOSE || count == 0) {
        return false;
    }

    if (scroll_list(c, &first, STEER_WINDOW, count)) {
        draw();
        return false;
    }

    const int32_t line = choice_index(c);

    if (line < 0 || (uint32_t) line >= STEER_WINDOW || first + (uint32_t) line >= count) {
        return false;
    }

    body = bodies[first + (uint32_t) line].body;
    snprintf(context, sizeof(context), "%s dead ahead", starNames.getName(body).buffer);
    state = TIME;
    timeInput.reference = get_now();
    timeInput.context = context;
    timeInput.open(this);
    return false;
}

void SteerByBody::resume() {
    if (state == CHOOSE) {
        draw();
        return;
    }

    if (state == TIME) {
        if (!timeInput.set) {
            state = CHOOSE;
            draw();
            return;
        }

        // The time on the device clock, on the next date past midnight UTC, as a sight's
        bool nextDay = false;
        when = time_of_day_after(get_now(), timeInput.hour(), timeInput.minute(), timeInput.second(), &nextDay);
        when.day += timeInput.days();
        normalise_date(&when.year, &when.month, &when.day);
        set_now(when);

        reading = card_entry_t();
        state = COMPASS;
        compassInput.open(this);
        return;
    }

    if (!reading.headingSet) {
        state = CHOOSE;
        draw();
        return;
    }

    keep();
}

// The body placed at the time, at the origin; the variation there then; the observation kept, and what it gives
void SteerByBody::keep() {
    compass_observation_t observation;
    bool caution = false;
    const bool made = body_observation(body, when, situation.position, Persistence.getHeightOfEye(), reading.heading,
                                       &observation, &caution);

    if (!made) {
        screen.message.show(parent, "No azimuth or no\nvariation at the\norigin: NOT kept");
        return;
    }

    const bool added = compassLog.begin() && compassLog.add(&observation);
    compassLog.end();

    if (!added) {
        LOG_ERROR("ER0806", "Compass log: the observation of body %u could not be added", (unsigned) body);
        screen.message.show(parent, "Observation NOT kept");
        return;
    }

    char azimuth[16];
    char compass[16];
    char variation[24];
    char deviation[16];
    char fit[24] = "no curve";
    deviation_curve_t curve;

    format_bearing(azimuth, sizeof(azimuth), observation.reference);
    format_heading_in(compass, sizeof(compass), observation.compass, 'C');
    format_deviation(variation, sizeof(variation), observation.variation);
    format_deviation(deviation, sizeof(deviation), observation_deviation(observation));

    if (deviation_curve(&curve)) {
        describe_fit(fit, sizeof(fit), curve);
    }

    char text[MESSAGE_LENGTH];
    snprintf(text, sizeof(text), "%.10s %s\nAzimuth   %s\nVariation %s\nCompass   %s\nDeviation %s\n%s",
             starNames.getName(body).buffer, caution ? "kept, CAUTION" : "kept", azimuth, variation,
             compass, deviation, fit);
    screen.message.show(parent, text);
}


// ************** The own variation

// The annual change as a rose gives it, in minutes: "7'E", "0'"
static void format_annual_change(char *text, const size_t size, const double degreesPerYear) {
    const double minutes = round(degreesPerYear * 60);
    snprintf(text, size, "%.0f'%s", fabs(minutes), minutes > 0 ? "E" : minutes < 0 ? "W" : "");
}

uint8_t OwnVariationValue::describe() {
    const own_variation_t own = Persistence.getOwnVariation();
    const position_p origin = places.origin();
    char variation[24];
    format_variation(variation, sizeof(variation), origin);

    if (!own.set) {
        file_text_12 model;
        double epoch = 0;
        double validUntil = 0;
        const bool spanned = magneticModel.span(&model, &epoch, &validUntil);

        screen.println("Variation, automatic");
        if (spanned) {
            screen.printf("%s %.0f-%.0f\n", model.buffer, epoch, validUntil);
        } else {
            screen.println("NO model");
        }
        screen.printf("Origin %s\n", origin.provenance == NOT_SET ? "not set" : variation);
        return 3;
    }

    char rose[24];
    char change[16];
    char place[32];
    format_deviation(rose, sizeof(rose), own.variation);
    format_annual_change(change, sizeof(change), own.annualChange);
    format_position_line(place, sizeof(place), position_at_lat_lon(own.latitude, own.longitude));

    screen.println("Variation, own");
    screen.printf("%s %.0f, %s/yr\n", rose, own.year, change);
    screen.println(place);
    screen.printf("Within %.1f nm\n", own.radius);
    screen.printf("Origin %s\n", origin.provenance == NOT_SET ? "not set" : variation);
    return 5;
}

void OwnPlaceWizard::done() {
    entry->own.latitude = latitudeInput.degrees;
    entry->own.longitude = longitudeInput.degrees;
    entry->stepDone = true;
    leave();
}

bool OwnPlaceWizard::reference(position_coords *position) const {
    if (entry->own.set) {
        *position = position_at_lat_lon(entry->own.latitude, entry->own.longitude);
        return true;
    }

    const position_p origin = places.origin();
    *position = origin.position;
    return origin.provenance != NOT_SET;
}

// The variation and the annual change go either side: west typed with a minus first
bool OwnNumberWizard::notifyCharacter(const char c) {
    const bool signed_ = number == OWN_VARIATION || number == OWN_CHANGE;
    return ScalarWizard::notifyCharacter(c) || (signed_ && c == '-' && keys.text()[0] == 0);
}

void OwnNumberWizard::printQuestion() {
    switch (number) {
        case OWN_VARIATION:
            screen.println("Variation, degrees,");
            screen.println("as the rose: East +,");
            screen.println("West - first");
            return;
        case OWN_YEAR:
            screen.println("The rose's year,");
            screen.println("as 2020");
            return;
        case OWN_CHANGE:
            screen.println("Annual change, ',");
            screen.println("East +, West - first");
            return;
        case OWN_RADIUS:
            screen.println("Holds within, nm,");
            screen.println("of the place");
            return;
    }
}

// The own variation's as it is, or a start: this year, no change, 5 nm
bool OwnNumberWizard::current(double *value) const {
    const own_variation_t &own = entry->own;
    const timepoint_t now = get_now();

    switch (number) {
        case OWN_VARIATION:
            *value = own.variation;
            return own.set;
        case OWN_YEAR:
            *value = own.set ? own.year : now.year;
            return own.set || now.year > 0;
        case OWN_CHANGE:
            *value = own.annualChange * 60;
            return true;
        case OWN_RADIUS:
            *value = own.set ? own.radius : 5;
            return true;
    }

    return false;
}

double OwnNumberWizard::lowest() const {
    return number == OWN_VARIATION ? -180 : number == OWN_YEAR ? 1900 : number == OWN_CHANGE ? -60 : 0.1;
}

double OwnNumberWizard::highest() const {
    return number == OWN_VARIATION ? 180 : number == OWN_YEAR ? 2100 : number == OWN_CHANGE ? 60 : 1000;
}

void OwnNumberWizard::formatValue(char *text, const size_t size, const double value) const {
    switch (number) {
        case OWN_VARIATION:
            format_deviation(text, size, value);
            return;
        case OWN_YEAR:
            snprintf(text, size, "%.0f", value);
            return;
        case OWN_CHANGE:
            format_annual_change(text, size, value / 60);
            return;
        case OWN_RADIUS:
            snprintf(text, size, "%.1f nm", value);
            return;
    }
}

void OwnNumberWizard::done() {
    own_variation_t &own = entry->own;

    switch (number) {
        case OWN_VARIATION:
            own.variation = input;
            break;
        case OWN_YEAR:
            own.year = input;
            break;
        case OWN_CHANGE:
            own.annualChange = input / 60;
            break;
        case OWN_RADIUS:
            own.radius = input;
            break;
    }

    entry->stepDone = true;
    leave();
}

void OwnVariationWizard::enter() {
    entry = own_entry_t();
    entry.own = Persistence.getOwnVariation();
    state = PLACE;
    placeWizard.open(this);
}

void OwnVariationWizard::resume() {
    // Esc at any step: nothing changed
    if (!entry.stepDone) {
        leave();
        return;
    }

    entry.stepDone = false;

    switch (state) {
        case PLACE:
            state = AT_VARIATION;
            variationWizard.open(this);
            return;
        case AT_VARIATION:
            state = AT_YEAR;
            yearWizard.open(this);
            return;
        case AT_YEAR:
            state = AT_CHANGE;
            changeWizard.open(this);
            return;
        case AT_CHANGE:
            state = AT_RADIUS;
            radiusWizard.open(this);
            return;
        case AT_RADIUS:
            keep();
            return;
    }
}

void OwnVariationWizard::keep() {
    own_variation_t own = entry.own;
    own.set = true;
    Persistence.setOwnVariation(own);
    const bool saved = save_persistence();

    LOG_STATUS("Own variation %.2f in %.0f, %.4f a year, at %.4f %.4f within %.1f nm", own.variation, own.year,
               own.annualChange, own.latitude, own.longitude, own.radius);

    char now[24] = "none";
    variation_t variation;
    const position_coords charted = position_at_lat_lon(own.latitude, own.longitude);
    const bool known = variation_found(charted, get_now(), &variation);

    if (known) {
        format_variation(now, sizeof(now), variation);
    }

    char text[MESSAGE_LENGTH];
    snprintf(text, sizeof(text), "Own variation set%s\nwithin %.1f nm\nThere now %s", saved ? "" : "\nNOT saved",
             own.radius, now);
    screen.message.show(parent, text);
}

bool AutomaticVariation::ask(char *text, const size_t size) {
    const own_variation_t own = Persistence.getOwnVariation();

    if (!own.set) {
        snprintf(text, size, "Already automatic:\nthe model's");
        return false;
    }

    char rose[24];
    format_deviation(rose, sizeof(rose), own.variation);
    snprintf(text, size, "Back to automatic?\nYour own %s of\n%.0f is cleared", rose, own.year);
    return true;
}

void AutomaticVariation::act() {
    Persistence.clearOwnVariation();
    const bool saved = save_persistence();

    LOG_STATUS("Own variation cleared: automatic");
    screen.message.show(parent, saved ? "Variation automatic:\nthe model's" : "Variation automatic\nNOT saved");
}
