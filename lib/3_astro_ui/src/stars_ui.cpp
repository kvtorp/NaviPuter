//
// Created by kvtor on 01/11/2026.
//

#include <stars_types.h>
#include <stars_calc.h>
#include <stars_fix.h>
#include <stars_ui.h>
#include <angles.h>
#include <vector.h>
#include <geodesy.h>
#include <persistence.h>
#include <device_clock.h>
#include <logging.h>

#include <ephemeris_files.h>
#include <observation_files.h>
#include <result_log.h>
#include <body_index.h>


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

    const bool wholeParsed = parse_digits(&cursor, &whole, &count);

    if (!wholeParsed) {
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

    const bool minutesParsed = parse_digits(&cursor, &minutes, &count);

    if (!minutesParsed) {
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

    const bool parsed = parse_altitude(keys.buffer, &degrees);

    if (!parsed) {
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


// ************** ObservationDetail

// Prints an angle in degrees as d'mm.m, rounded to a tenth of a minute
static void print_angle(const char *label, const double degrees) {
    const long tenths = lround(fabs(degrees) * 600.0);

    screen.canvas->printf("%s%s%ld'%02ld.%ld\n", label, degrees < 0 ? "-" : "", tenths / 600, (tenths / 10) % 60,
                          tenths % 10);
}

void ObservationDetail::setObservation(const uint32_t n, const observation_t *shown) {
    number = n;
    observation = shown;
}

void ObservationDetail::display() {
    keys.setListener(this);
    keys.clearPrompt();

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
            parent->display();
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
    screen.message.setMessage(wrapRemove());
    screen.message.setParent(this->parent);
    screen.message.display();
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


// ************** ExcludeObservationDetail

void ExcludeObservationDetail::setObservation(const uint32_t n, observation_t *shown) {
    ObservationDetail::setObservation(n, shown);
    excluded = shown;
}

const char *ExcludeObservationDetail::prompt() const {
    return "1: Back  0: Exclude";
}

void ExcludeObservationDetail::act() {
    screen.message.setMessage(wrapExclude());
    screen.message.setPosition(nullptr);
    screen.message.setParent(this->parent);
    screen.message.display();
}

// Only the state changes: the entered values and the reduction stay, for inspection
const char *ExcludeObservationDetail::wrapExclude() {
    excluded->state = observation_t::EXCLUDED;
    const bool stored = observationList.setObservation(number, excluded);

    if (!stored) {
        LOG_ERROR("ER0529", "Observation %lu could not be saved as excluded", (unsigned long) (number + 1));
        return "Could not exclude\nobservation";
    }

    LOG_STATUS("Observation %lu excluded", (unsigned long) (number + 1));

    return "Observation excluded\nReset brings it back";
}


// ************** ListObservations

void ListObservations::display() {
    // The window stays where it was, unless observations have gone from under it
    first = first < observationList.getObservationCount() ? first : 0;
    detail.setParent(this);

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
    detail.display();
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


// ************** CalculateIntercepts

void CalculateIntercepts::display() {
    screen.clearScreen();
    screen.canvas->println("Calculating...");
    screen.update();

    wrapCalculate();

    const position_p origin = Persistence.getOrigin();

    screen.message.setMessage(resultMessage);
    screen.message.setPosition(originSet ? &origin.position : nullptr);
    screen.message.setParent(this->parent);
    screen.message.display();
}

/*
 * The text of a result with a fix: outcome, sights used, CEP50 and CEP75, and for a converged fix a label for the
 * verdict, so that it does not rest on colour alone. Shown by Calculate and by Plot on Enter.
 */
static void describe_fix(const fix_result_t &fix, char *text, const size_t size) {
    if (fix.outcome != fix_result_t::CONVERGED) {
        snprintf(text, size, "Not converging\n%lu of %lu sights used\nCEP50 %.1f CEP75 %.1f nm",
                 (unsigned long) fix.usedCount, (unsigned long) fix.sightCount, fix.cep50, fix.cep75);
        return;
    }

    const char *label =
        fix.legendary ? "LEGENDARY" :
        fix.shape == fix_result_t::CONSISTENT ? "OK" :
        fix.shape == fix_result_t::HEAVY_TAIL ? "CHECK: heavy tail" : "TOO FEW to judge";

    snprintf(text, size, "Fix, %lu iterations\n%lu of %lu sights used\nCEP50 %.1f CEP75 %.1f nm\n%s",
             (unsigned long) fix.iterations, (unsigned long) fix.usedCount, (unsigned long) fix.sightCount,
             fix.cep50, fix.cep75, label);
}

void CalculateIntercepts::wrapCalculate() {
    fix_result_t result;

    originSet = false;

    const bool calculated = calculate_fix(Persistence.getShapeRatioThreshold(), &result);

    if (!calculated && result.sightCount > FIX_MAX_SIGHTS) {
        snprintf(resultMessage, sizeof(resultMessage), "Too many sights\n%lu, at most %lu",
                 (unsigned long) result.sightCount, (unsigned long) FIX_MAX_SIGHTS);
        return;
    }

    if (!calculated) {
        LOG_ERROR("ER0517", "Fix could not be calculated");
        snprintf(resultMessage, sizeof(resultMessage), "Calculation failed\nDetails on Serial");
        return;
    }

    if (result.outcome == fix_result_t::NO_FIX) {
        snprintf(resultMessage, sizeof(resultMessage), "%lu sights\nNo intercepts\nOrigin not set",
                 (unsigned long) result.sightCount);
        return;
    }

    describe_fix(result, resultMessage, sizeof(resultMessage));
    const size_t length = strlen(resultMessage);
    originSet = true;

    // A converged fix is taken as provided: it takes precedence over any calculated value
    const bool converged = result.outcome == fix_result_t::CONVERGED;
    Persistence.setOriginLocation(result.position.location, converged ? PROVIDED : CALCULATED);
    const bool saved = save_persistence();

    snprintf(resultMessage + length, sizeof(resultMessage) - length, "%s%s%s",
             converged ? "" : "\nOrigin calculated",
             saved ? "" : "\nOrigin not saved",
             result.logged ? "" : "\nResult not logged");
}


// ************** PlotResult

// nm. The bold circle of the plot, and the smallest radius that sets its scale. Smaller than the legendary radius, so
// that a tight fix is not cramped inside it
static constexpr double PLOT_FLOOR_RADIUS = 1.0;

// The colours are RGB565: a uint32_t colour would be taken as RGB888
static constexpr uint16_t PLOT_INTERCEPT_COLOUR = TFT_WHITE;
static constexpr uint16_t PLOT_GOOD_COLOUR = TFT_GREEN;
static constexpr uint16_t PLOT_BAD_COLOUR = TFT_RED;
static constexpr uint16_t PLOT_LEGENDARY_COLOUR = TFT_GOLD;
static constexpr uint16_t PLOT_FLOOR_COLOUR = TFT_DARKGREY;
static constexpr uint16_t PLOT_LABEL_COLOUR = TFT_WHITE;
// A light blue: pure blue is too dark to see on black
static constexpr uint16_t PLOT_SELECTED_COLOUR = 0x547F;

// Pixels, the arrowhead of a point off the screen
static constexpr int32_t PLOT_ARROW_LENGTH = 6;
static constexpr int32_t PLOT_ARROW_HALF_WIDTH = 3;

// A radius in nm as pixels, kept to what can be drawn
static int32_t to_pixels(const double nm, const double scale) {
    return (int32_t) lround(std::min(nm * scale, 10000.0));
}

void PlotResult::display() {
    detail.setParent(this);
    selected = keepSelection ? selected : NO_OBSERVATION;
    keepSelection = false;
    draw();
}

void PlotResult::draw() {
    const char *problem = wrapPlot();

    if (problem != nullptr) {
        screen.restoreLayout();
        screen.message.setMessage(problem);
        screen.message.setPosition(nullptr);
        screen.message.setParent(this->parent);
        screen.message.display();
        return;
    }

    keys.setListener(this);
    screen.updateFullScreen();
}

// The arrow keys, unshifted: ; up and , left step back, . down and / right step forward
bool PlotResult::notifyCharacter(const char c) {
    switch (c) {
        case ';':
        case ',':
            step(-1);
            break;
        case '.':
        case '/':
            step(1);
            break;
        default:
            leave();
            break;
    }

    return false;
}

// Through no observation, then each observation of the result in turn, and around
void PlotResult::step(const int32_t direction) {
    const int32_t states = (int32_t) result.observationCount + 1;
    const int32_t current = selected == NO_OBSERVATION ? 0 : selected + 1;
    const int32_t next = (current + direction + states) % states;

    selected = next == 0 ? NO_OBSERVATION : next - 1;
    draw();
}

// The result as text, with its position; from there any key goes back to the menu
void PlotResult::showText() {
    describe_fix(result.fix, text, sizeof(text));

    screen.restoreLayout();
    screen.message.setMessage(text);
    screen.message.setPosition(&result.fix.position);
    screen.message.setParent(this->parent);
    screen.message.display();
}

void PlotResult::notifyEsc() {
    leave();
}

void PlotResult::notifyTab() {
    leave();
}

void PlotResult::notifyDel() {
    leave();
}

void PlotResult::notifyEnter() {
    if (selected == NO_OBSERVATION) {
        showText();
        return;
    }

    openSelected();
}

// The selected observation as it is in the list now; back and delete come back to the plot, with the selection kept
void PlotResult::openSelected() {
    keepSelection = true;
    const char *problem = wrapOpenSelected();
    screen.restoreLayout();

    if (problem != nullptr) {
        screen.message.setMessage(problem);
        screen.message.setPosition(nullptr);
        screen.message.setParent(this);
        screen.message.display();
        return;
    }

    detail.setObservation((uint32_t) selected, &observation);
    detail.display();
}

/*
 * The result keeps the observations as they were. The list may have changed since, by a delete or a Clear, so the
 * observation at the same number must be the same sight: body, time and sight as entered.
 */
const char *PlotResult::wrapOpenSelected() {
    const uint32_t number = (uint32_t) selected;

    if (number >= observationList.getObservationCount()) {
        return "Observation no longer\nin the list";
    }

    const bool fetched = observationList.getObservation(number, &observation);

    if (!fetched) {
        LOG_ERROR("ER0528", "Observation %lu could not be read for showing from the plot", (unsigned long) (number + 1));
        return "Observation could\nnot be read";
    }

    const timepoint_t &listed = observation.step0.timepoint;
    const timepoint_t &logged = selectedObservation.time;
    const bool same =
        observation.step0.body == selectedObservation.body &&
        observation.step0.rawSight == selectedObservation.rawSight &&
        listed.year == logged.year && listed.month == logged.month && listed.day == logged.day &&
        listed.hour == logged.hour && listed.minute == logged.minute && listed.second == logged.second;

    if (!same) {
        return "List has changed:\nnot the same sight";
    }

    return nullptr;
}

void PlotResult::leave() {
    screen.restoreLayout();
    parent->display();
}

const char *PlotResult::wrapPlot() {
    const bool opened = resultLog.begin();

    if (!opened) {
        LOG_ERROR("ER0524", "Result log could not be opened for plotting");
        return "Result log\nnot available";
    }

    const uint32_t count = resultLog.results.getCount();

    if (count == 0) {
        resultLog.end();
        return "No results yet\nCalculate first";
    }

    const bool fetched = resultLog.results.get(count - 1, &result);

    if (!fetched) {
        LOG_ERROR("ER0525", "Last result could not be read for plotting");
        resultLog.end();
        return "Last result\ncould not be read";
    }

    if (result.fix.outcome == fix_result_t::NO_FIX) {
        resultLog.end();
        return "Last result:\nno fix";
    }

    screen.clearFullScreen();

    // The reference circle is a quarter of the height: CEP50, or the 1 nm circle if CEP50 is smaller
    const int32_t width = screen.canvas->width();
    const int32_t height = screen.canvas->height();
    const double scale = 0.25 * height / std::max(result.fix.cep50, PLOT_FLOOR_RADIUS);

    drawRings(width / 2, height / 2, scale);
    const char *problem = drawIntercepts(width / 2, height / 2, scale, false);

    if (problem == nullptr) {
        problem = readSelected();
    }

    // The selected observation's intercepts last, over the labels as well, so that nothing covers them
    drawLabels(width, height);

    if (problem == nullptr && selected != NO_OBSERVATION) {
        problem = drawIntercepts(width / 2, height / 2, scale, true);
    }

    resultLog.end();

    LOG_STATUS("Plotted result %lu: CEP50 %.3f nm, CEP75 %.3f nm, %lu intercepts, %.3f px/nm, observation %ld",
               (unsigned long) (count - 1), result.fix.cep50, result.fix.cep75,
               (unsigned long) result.interceptCount, scale, (long) (selected + 1));

    return problem;
}

void PlotResult::drawRings(const int32_t centreX, const int32_t centreY, const double scale) {
    const fix_result_t &fix = result.fix;
    const uint16_t floor_colour = fix.legendary ? PLOT_LEGENDARY_COLOUR : PLOT_FLOOR_COLOUR;
    const uint16_t cep50_colour = fix.outcome == fix_result_t::CONVERGED ? PLOT_GOOD_COLOUR : PLOT_BAD_COLOUR;
    const uint16_t cep75_colour = fix.shape == fix_result_t::HEAVY_TAIL ? PLOT_BAD_COLOUR : PLOT_GOOD_COLOUR;

    // Bold: three pixels wide
    const int32_t floor = to_pixels(PLOT_FLOOR_RADIUS, scale);

    for (int32_t r = floor - 1; r <= floor + 1; r++) {
        screen.canvas->drawCircle(centreX, centreY, r, floor_colour);
    }

    screen.canvas->drawCircle(centreX, centreY, to_pixels(fix.cep75, scale), cep75_colour);
    screen.canvas->drawCircle(centreX, centreY, to_pixels(fix.cep50, scale), cep50_colour);
}

/*
 * The pool intercepts of the result, north up: those of the selected observation if participating, the others if
 * not. Offsets from the fix are taken in its tangent plane, east and north: at the distances that are drawn, the
 * same as on the sphere.
 */
const char *PlotResult::drawIntercepts(const int32_t centreX, const int32_t centreY, const double scale,
                                       const bool participating) {
    const Vector3D &fix = result.fix.position.location;
    Vector3D north = {};
    Vector3D east = {};
    const bool axesFound = horizon_axes(fix, &north, &east);

    // At a pole any direction is south; east is then taken along the y axis
    east = axesFound ? east : Vector3D{ .x = 0, .y = 1, .z = 0 };
    north = axesFound ? north : cross(fix, east);
    const uint16_t colour = participating ? PLOT_SELECTED_COLOUR : PLOT_INTERCEPT_COLOUR;

    for (uint32_t i = 0; i < result.interceptCount; i++) {
        result_intercept_t intercept;
        const bool fetched = resultLog.intercepts.get(result.firstIntercept + i, &intercept);

        if (!fetched) {
            LOG_ERROR("ER0526", "Intercept %lu of the result could not be read for plotting", (unsigned long) i);
            return "Intercepts could\nnot be read";
        }

        // The result log holds every observation of the list, in order, so the selection is a list number
        const bool part_of_selected = selected != NO_OBSERVATION &&
                                      (intercept.leftObservation == (uint32_t) selected ||
                                       intercept.rightObservation == (uint32_t) selected);

        if (part_of_selected != participating) {
            continue;
        }

        // Pixels from the centre, y down the screen
        const double x = dot(intercept.location, east) * NM_PER_RADIAN * scale;
        const double y = -dot(intercept.location, north) * NM_PER_RADIAN * scale;

        drawPoint(centreX, centreY, x, y, colour);
    }

    return nullptr;
}

/*
 * A point on the screen as a dot. Off the screen, as an arrowhead pointing north, south, east or west, its tip where
 * the line from the fix through the point leaves the screen.
 */
void PlotResult::drawPoint(const int32_t centreX, const int32_t centreY, const double x, const double y,
                           const uint16_t colour) {
    const int32_t right = screen.canvas->width() - 1;
    const int32_t bottom = screen.canvas->height() - 1;
    const double screenX = centreX + x;
    const double screenY = centreY + y;

    if (screenX >= 0 && screenX <= right && screenY >= 0 && screenY <= bottom) {
        screen.canvas->fillCircle((int32_t) lround(screenX), (int32_t) lround(screenY), 1, colour);
        return;
    }

    // How far along the line each edge is met; the nearer one is where it leaves the screen
    const double toSide = x > 0 ? (right - centreX) / x : x < 0 ? -centreX / x : INFINITY;
    const double toEnd = y > 0 ? (bottom - centreY) / y : y < 0 ? -centreY / y : INFINITY;
    const double along = std::min(toSide, toEnd);
    const int32_t tipX = (int32_t) lround(std::max(0.0, std::min((double) right, centreX + along * x)));
    const int32_t tipY = (int32_t) lround(std::max(0.0, std::min((double) bottom, centreY + along * y)));
    const int32_t length = PLOT_ARROW_LENGTH;
    const int32_t half = PLOT_ARROW_HALF_WIDTH;

    if (toSide <= toEnd) {
        // East or west edge
        const int32_t baseX = x > 0 ? tipX - length : tipX + length;
        screen.canvas->fillTriangle(tipX, tipY, baseX, tipY - half, baseX, tipY + half, colour);
        return;
    }

    // North or south edge
    const int32_t baseY = y > 0 ? tipY - length : tipY + length;
    screen.canvas->fillTriangle(tipX, tipY, tipX - half, baseY, tipX + half, baseY, colour);
}

// The selected observation as logged with the result, for its verdict and residual
const char *PlotResult::readSelected() {
    if (selected == NO_OBSERVATION) {
        return nullptr;
    }

    const bool fetched = resultLog.observations.get(result.firstObservation + (uint32_t) selected,
                                                    &selectedObservation);

    if (!fetched) {
        LOG_ERROR("ER0527", "Observation %ld of the result could not be read for plotting", (long) (selected + 1));
        return "Observation could\nnot be read";
    }

    return nullptr;
}

/*
 * N at the top, north being up. The selected observation's number in the lower left corner, red if the fix did not
 * use it (inaccurate, suspect, or not complete), followed by its residual at the fix in minutes of arc if it was
 * reduced there. A reduced observation always has an altitude; one that was not has all zeroes.
 */
void PlotResult::drawLabels(const int32_t width, const int32_t height) {
    screen.canvas->setTextColor(PLOT_LABEL_COLOUR);
    screen.canvas->setTextDatum(textdatum_t::top_center);
    screen.canvas->drawString("N", width / 2, 0);

    if (selected != NO_OBSERVATION) {
        const bool used = selectedObservation.state == observation_t::COMPLETE;
        const bool reduced = selectedObservation.observedAltitude != 0;
        char number[24];
        snprintf(number, sizeof(number), "%ld", (long) (selected + 1));

        if (reduced) {
            snprintf(number, sizeof(number), "%ld %+.1f'", (long) (selected + 1), selectedObservation.residual);
        }

        screen.canvas->setTextColor(used ? PLOT_SELECTED_COLOUR : PLOT_BAD_COLOUR);
        screen.canvas->setTextDatum(textdatum_t::bottom_left);
        screen.canvas->drawString(number, 0, height - 1);
    }

    // Back to how the rest of the program writes
    screen.canvas->setTextDatum(textdatum_t::top_left);
    screen.canvas->setTextColor(TFT_WHITE);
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


// ************** ResetObservations

void ResetObservations::display() {
    const uint32_t count = observationList.getObservationCount();
    uint32_t failed = 0;

    for (uint32_t number = 0; number < count; number++) {
        const bool wasReset = reset(number);
        failed += wasReset ? 0 : 1;
    }

    LOG_STATUS("%lu observations reset, %lu failed", (unsigned long) (count - failed), (unsigned long) failed);

    static char message[48];
    snprintf(message, sizeof(message), "%lu observations reset\n%lu failed", (unsigned long) (count - failed),
             (unsigned long) failed);

    screen.message.setMessage(message);
    screen.message.setParent(this->parent);
    screen.message.display();
}

bool ResetObservations::reset(const uint32_t number) {
    const bool fetched = observationList.getObservation(number, &observation);

    if (!fetched) {
        LOG_ERROR("ER0521", "Observation %lu could not be read for reset", (unsigned long) (number + 1));
        return false;
    }

    // Only what was entered is kept, the same way the wizard makes a new observation
    const auto entered = observation.step0;
    observation = observation_t{};

    step0_set_measurements(&observation, entered.body, entered.timepoint, entered.rawSight, entered.limb,
                           entered.indexCompensation, entered.heightOfEye);

    for (int i = 0; i < reduce_sight.length && observation.state != observation_t::ERROR; i++) {
        reduce_sight.bullets[i](&observation);
    }

    if (observation.state != observation_t::COMPLETE) {
        // The stored observation is left as it was
        LOG_ERROR("ER0522", "Observation %lu could not be reduced on reset", (unsigned long) (number + 1));
        return false;
    }

    const bool stored = observationList.setObservation(number, &observation);

    if (!stored) {
        LOG_ERROR("ER0523", "Observation %lu could not be saved on reset", (unsigned long) (number + 1));
        return false;
    }

    return true;
}


AlmanacBase almanac = AlmanacBase();


// Settings

// Shows the outcome of a setting, and goes back to the parent
static void show_setting(KeyboardListener *parent, const char *message) {
    screen.message.setMessage(message);
    screen.message.setPosition(nullptr);
    screen.message.setParent(parent);
    screen.message.display();
}


void HeightOfEyeWizard::display() {
    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Height of eye, m");
    screen.canvas->printf("Now %.1f m\n", Persistence.getHeightOfEye());
    screen.canvas->println("For new observations");
    screen.update();
}


void HeightOfEyeWizard::done() {
    keys.clearPrompt();

    // The range the sight reduction accepts
    if (!(input >= 0 && input < 20000)) {
        show_setting(parent, "Not a height of eye\n0 to 20000 m");
        return;
    }

    Persistence.setHeightOfEye(input);
    LOG_STATUS("Height of eye set to %.2f m", input);

    const bool saved = save_persistence();
    show_setting(parent, saved ? "Height of eye set" : "Height of eye\nnot saved");
}


void ShapeRatioWizard::display() {
    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Shape ratio threshold");
    screen.canvas->printf("Now %.2f, default %.1f\n", Persistence.getShapeRatioThreshold(),
                          DEFAULT_SHAPE_RATIO_THRESHOLD);
    screen.canvas->println("CEP75/CEP50 above it:");
    screen.canvas->println("heavy tail");
    screen.update();
}


void ShapeRatioWizard::done() {
    keys.clearPrompt();

    // CEP75 is never below CEP50, so a threshold below 1 would call every fix heavy tailed
    if (!(input >= 1 && input <= 10)) {
        show_setting(parent, "Not a shape ratio\n1 to 10");
        return;
    }

    Persistence.setShapeRatioThreshold(input);
    LOG_STATUS("Shape ratio threshold set to %.3f", input);

    const bool saved = save_persistence();
    show_setting(parent, saved ? "Shape ratio set" : "Shape ratio\nnot saved");
}
