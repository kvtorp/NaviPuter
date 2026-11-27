//
// Created by kvtor on 01/11/2026.
//

#include <stars_base.h>
#include <stars_calc.h>
#include <stars_ui.h>
#include <angles.h>
#include <positions.h>
#include <logging.h>

#include "stars_persistence.h"


void AlmanacBase::setBody(uint8_t b) {
    body = b;
}



void AlmanacBase::display() {
    keys.setListener(this);
    screen.clearScreen();
    screen.canvas->println("Almanac");

    computeBody();

    screen.update();
}

void AlmanacBase::computeBody() {
    almanac_t observation;

    step0_set_time_body(&observation, get_now(), body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length; i++) {
        calculate_sky_position.bullets[i](&observation);
        if (observation.state == almanac_t::ERROR) {
            LOG_ERROR("ER0501", "Error calculating position");
            screen.canvas->println("Error calculating position");
            return;
        }
    }

    if (observation.state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0502", "State machine stuck");
        screen.canvas->println("State machine stuck");
        return;
    }

    serial_dump_observation(observation);

    double latitude = rad2deg(asin(observation.step10.directionOfDate.z));
    double longitude = rad2deg(atan2(observation.step10.directionOfDate.y, observation.step10.directionOfDate.x));

    if (longitude < 0) {
        longitude += 360;
    }

    screen.canvas->println(starNames.getName(body).buffer);

    int degrees, hours, minutes;
    double seconds;

    longitude = longitude / 15;
    hours = int(longitude);
    longitude = longitude - hours;
    longitude = longitude * 60;
    minutes = int(longitude);
    longitude = longitude - minutes;
    seconds = longitude * 60;

    screen.canvas->print(hours);
    screen.canvas->print("h ");
    screen.canvas->print(minutes);
    screen.canvas->print(" ");
    screen.canvas->println(seconds);

    degrees = int(latitude);
    latitude = abs(latitude) - abs(degrees);
    latitude = latitude * 60;
    minutes = int(latitude);
    latitude = latitude - minutes;
    seconds = latitude * 60;

    screen.canvas->print(degrees);
    screen.canvas->print("d ");
    screen.canvas->print(minutes);
    screen.canvas->print(" ");
    screen.canvas->println(seconds);
}

void DisplayDate::display() {
    screen.message.setMessage("Date:");
    screen.message.setDate(get_now());

    screen.message.setParent(this->parent);
    screen.message.display();
}

void DisplayTime::display() {
    screen.message.setMessage("Time:");
    screen.message.setTime(get_now());

    screen.message.setParent(this->parent);
    screen.message.display();
}

void BodyChooser::display() {
    input = {};
    found = BodyIndex.lookup(input);
    keys.setListener(this);
    keys.clearPrompt();
    draw();
}

bool BodyChooser::notifyCharacter(char c) {
    if (input.length >= FILE_STRING_LENGTH || !Index::isLegalCharacter(c)) {
        return false;
    }

    input.buffer[input.length] = Index::getIndexEdge(c);
    input.length++;
    found = BodyIndex.lookup(input);
    draw();

    return true;
}

void BodyChooser::draw() {
    screen.clearScreen();
    if (found.count == 0) {
        screen.canvas->println("No matches");
    }
    for (int i = 0; i < found.count; i++) {
        screen.canvas->println(starNames.getName(found.results[i]).buffer);
    }
    screen.update();
}

void BodyChooser::notifyEsc() {
    keys.clearPrompt();
    parent->display();
}

void BodyChooser::notifyTab() {
    // Spool forward to the first vertex with a number of edges different from one
    // Autocompletes either to what is being written, or to the first choice of letter
    // Eg V - tab gives VE as VEnus and VEga are the two options
    file_string in;

    for (int i = 0; i < FILE_STRING_LENGTH && keys.buffer[i] != 0; i++) {
        in.buffer[i] = keys.buffer[i];
    }

    BodyIndex.autocomplete(&in);

    for (int i = 0; i <= FILE_STRING_LENGTH; i++) {
        keys.buffer[i] = in.buffer[i];
    }

    keys.length = strlen(keys.buffer);

    input = {};

    for (int i = 0; i < FILE_STRING_LENGTH && in.buffer[i] != 0; i++) {
        if (Index::isLegalCharacter(in.buffer[i])) {
            input.buffer[input.length] = Index::getIndexEdge(in.buffer[i]);
            input.length++;
        }
    }

    found = BodyIndex.lookup(input);

    draw();
    keys.prompt();
}

void BodyChooser::notifyDel() {
    input.length--;
    found = BodyIndex.lookup(input);
    draw();
}

void BodyChooser::notifyEnter() {
    if (found.count == 0) {
        return;
    }

    bodyChosen(found.results[0]);
}

void BodyChooser::bodyChosen(const uint8_t body) {
    almanac.setParent(this->parent);
    almanac.setBody(body);
    almanac.display();
    keys.clearPrompt();
    keys.prompt();
}


// ************** BodyInput

void BodyInput::display() {
    body = SOLAR_INVALID;
    set = false;

    BodyChooser::display();
}

void BodyInput::notifyEsc() {
    set = false;
    keys.clearPrompt();
    parent->display();
}

void BodyInput::bodyChosen(const uint8_t b) {
    body = b;
    set = true;
    keys.clearPrompt();
    parent->display();
}


// ************** LimbInput

void LimbInput::display() {
    limb = LIMB_CENTER;
    set = false;

    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Observed limb");
    screen.canvas->println("1: Lower");
    screen.canvas->println("2: Center");
    screen.canvas->println("3: Upper");
    screen.update();
}

bool LimbInput::notifyCharacter(const char c) {
    switch (c) {
        case '1':
            limb = LIMB_LOWER;
            break;
        case '2':
            limb = LIMB_CENTER;
            break;
        case '3':
            limb = LIMB_UPPER;
            break;
        default:
            return false;
    }

    set = true;
    parent->display();

    return false;
}

void LimbInput::notifyEsc() {
    set = false;
    parent->display();
}

void LimbInput::notifyTab() {
}

void LimbInput::notifyDel() {
}

void LimbInput::notifyEnter() {
}


// ************** AltitudeInput

static bool parse_digits(const char **cursor, double *value, int *count) {
    *value = 0;
    *count = 0;

    while (**cursor >= '0' && **cursor <= '9') {
        *value = *value * 10 + (**cursor - '0');
        (*cursor)++;
        (*count)++;
    }

    return *count > 0;
}

static double parse_fraction(const char **cursor) {
    // Exact for the digits a user can type: accumulate as an integer, divide once
    double numerator = 0;
    double denominator = 1;

    while (**cursor >= '0' && **cursor <= '9') {
        numerator = numerator * 10 + (**cursor - '0');
        denominator *= 10;
        (*cursor)++;
    }

    return numerator / denominator;
}

/*
 * Accepts
 *   dd.ddddddd   decimal degrees (fraction optional)
 *   dd'mm.m'     degrees and decimal minutes (fraction and trailing ' optional), minutes below 60
 * and returns the angle in degrees.
 */
static bool parse_altitude(const char *text, double *degrees) {
    const char *cursor = text;
    double whole = 0;
    int count = 0;

    if (!parse_digits(&cursor, &whole, &count)) {
        return false;
    }

    if (*cursor == '\0') {
        *degrees = whole;
        return true;
    }

    if (*cursor == '.') {
        cursor++;
        const double fraction = parse_fraction(&cursor);

        if (*cursor != '\0') {
            return false;
        }

        *degrees = whole + fraction;
        return true;
    }

    if (*cursor != '\'') {
        return false;
    }

    cursor++;

    double minutes = 0;

    if (!parse_digits(&cursor, &minutes, &count)) {
        return false;
    }

    if (*cursor == '.') {
        cursor++;
        minutes += parse_fraction(&cursor);
    }

    if (*cursor == '\'') {
        cursor++;
    }

    if (*cursor != '\0' || minutes >= 60) {
        return false;
    }

    *degrees = whole + minutes / 60;
    return true;
}

void AltitudeInput::display() {
    altitude = 0;
    set = false;

    keys.setListener(this);
    keys.clearPrompt();

    draw(false);
}

void AltitudeInput::draw(const bool invalid) {
    screen.clearScreen();
    screen.canvas->println("Sextant altitude");
    screen.canvas->println("dd.ddddd or dd'mm.m'");
    if (invalid) {
        screen.canvas->println();
        screen.canvas->println("Not a valid angle");
    }
    screen.update();
}

bool AltitudeInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '.' || c == '\'';
}

void AltitudeInput::notifyEsc() {
    set = false;
    keys.clearPrompt();
    parent->display();
}

void AltitudeInput::notifyTab() {
}

void AltitudeInput::notifyDel() {
}

void AltitudeInput::notifyEnter() {
    double degrees = 0;

    keys.buffer[keys.length] = '\0';

    if (!parse_altitude(keys.buffer, &degrees)) {
        LOG_ERROR("ER0503", "Altitude did not parse");
        keys.clearPrompt();
        draw(true);
        return;
    }

    altitude = deg2rad(degrees);
    set = true;
    keys.clearPrompt();
    parent->display();
}


// ************** ObservationWizard

void ObservationWizard::setParent(KeyboardListener *p) {
    parent = p;
    state = BODY;
}

void ObservationWizard::display() {
    switch (state) {
        case BODY:
            bodyInput.setParent(this);
            state = BODY_ENTERED;
            bodyInput.display();
            break;

        case BODY_ENTERED:
            if (!bodyInput.set) {
                abort();
                return;
            }

            if (bodyInput.body == SOLAR_SUN || bodyInput.body == SOLAR_MOON) {
                limbInput.setParent(this);
                state = LIMB_ENTERED;
                limbInput.display();
            } else {
                limbInput.limb = LIMB_CENTER;
                askAltitude();
            }
            break;

        case LIMB_ENTERED:
            if (!limbInput.set) {
                abort();
                return;
            }

            askAltitude();
            break;

        case ALTITUDE_ENTERED:
            if (!altitudeInput.set) {
                abort();
                return;
            }

            process();
            break;
    }
}

void ObservationWizard::askAltitude() {
    altitudeInput.setParent(this);
    state = ALTITUDE_ENTERED;
    altitudeInput.display();
}

void ObservationWizard::abort() {
    state = BODY;
    parent->display();
}

void ObservationWizard::process() {
    state = BODY;

    wrapProcess();

    screen.message.setMessage(resultMessage);
    screen.message.setParent(parent);
    screen.message.display();
}

void ObservationWizard::wrapProcess() {
    observation = observation_t{};

    // Index correction and height of eye are zero for now
    step0_set_measurements(
        &observation,
        bodyInput.body, get_now(), altitudeInput.altitude, limbInput.limb,
        0, 0);

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    if (observation.state != observation_t::COMPLETE) {
        LOG_ERROR("ER0504", "Sight reduction failed");
        snprintf(resultMessage, sizeof(resultMessage), "Sight reduction failed\nNot saved");
        return;
    }

    uint32_t number = 0;

    if (!observationList.addObservation(&observation, &number)) {
        LOG_ERROR("ER0505", "Observation could not be saved");
        snprintf(resultMessage, sizeof(resultMessage), "Sight reduced, but\ncould not be saved");
        return;
    }

    snprintf(resultMessage, sizeof(resultMessage), "Observation %lu saved\n%s",
             (unsigned long) number + 1, starNames.getName(bodyInput.body).buffer);
}

bool ObservationWizard::notifyCharacter(const char c) {
    return false;
}

void ObservationWizard::notifyEsc() {
}

void ObservationWizard::notifyTab() {
}

void ObservationWizard::notifyDel() {
}

void ObservationWizard::notifyEnter() {
}


// ************** ListObservations

void ListObservations::display() {
    first = 0;

    keys.setListener(this);
    keys.clearPrompt();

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
            return false;
    }

    draw();

    return false;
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
        if (!observationList.getObservation(first + i, &observation)) {
            LOG_ERROR("ER0506", "Observation could not be read for listing");
            screen.canvas->println("Read failed");
            return;
        }

        screen.canvas->print(i + 1);
        // The space after the colon carries the marker: ! for an observation found inaccurate
        screen.canvas->print(observation.state == observation_t::INACCURATE ? ":!" : ": ");
        screen.canvas->println(starNames.getName(observation.step0.body).buffer);
    }
}


// ************** CalculateIntercepts

void CalculateIntercepts::display() {
    uint32_t interceptCount = 0;

    screen.clearScreen();
    screen.canvas->println("Calculating...");
    screen.update();

    wrapCalculate();

    screen.message.setMessage(resultMessage);
    screen.message.setPosition(originSet ? &Positions.origin.position : nullptr);
    screen.message.setParent(this->parent);
    screen.message.display();
}

void CalculateIntercepts::wrapCalculate() {
    uint32_t interceptCount = 0;
    uint32_t inlierCount = 0;
    position_coords origin;

    originSet = false;

    if (!compute_intercept_list(&interceptCount)) {
        LOG_ERROR("ER0507", "Intercepts could not be calculated");
        snprintf(resultMessage, sizeof(resultMessage), "Calculation failed\n%lu intercepts saved",
                 (unsigned long) interceptCount);
        return;
    }

    if (!compute_inlier_origin(&origin, &inlierCount)) {
        LOG_ERROR("ER0508", "Inlier origin could not be calculated");
        snprintf(resultMessage, sizeof(resultMessage), "%lu intercepts\nInlier filter failed",
                 (unsigned long) interceptCount);
        return;
    }

    if (inlierCount == 0) {
        // No intercepts: nothing to set
        snprintf(resultMessage, sizeof(resultMessage), "No intercepts\nOrigin not set");
        return;
    }

    // Calculated for now; once iteration is complete, the final fix is to be set as provided
    Positions.setCalculatedOrigin(origin);
    originSet = true;

    uint32_t inaccurateCount = 0;

    if (!mark_inaccurate_observations(&inaccurateCount)) {
        LOG_ERROR("ER0509", "Observations could not be checked against the inliers");
        snprintf(resultMessage, sizeof(resultMessage), "%lu of %lu intercepts\nused, origin set\nSight check failed",
                 (unsigned long) inlierCount, (unsigned long) interceptCount);
        return;
    }

    snprintf(resultMessage, sizeof(resultMessage), "%lu of %lu intercepts\nused, origin set\n%lu sights off",
             (unsigned long) inlierCount, (unsigned long) interceptCount, (unsigned long) inaccurateCount);
}


// ************** ClearObservations

void ClearObservations::display() {
    // Intercepts and fixes are made from the observations, so they go too
    const bool observationsCleared = observationList.clear();
    const bool interceptsCleared = interceptList.clear();
    const bool fixesCleared = fixList.clear();

    const char *message = observationsCleared && interceptsCleared && fixesCleared
                              ? "Observations cleared"
                              : "Could not clear\nobservations";

    screen.message.setMessage(message);
    screen.message.setParent(this->parent);
    screen.message.display();
}


AlmanacBase almanac = AlmanacBase();