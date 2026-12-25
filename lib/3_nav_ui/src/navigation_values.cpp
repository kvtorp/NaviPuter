#include "navigation_values.h"
#include <navigation.h>
#include <persistence.h>
#include <places.h>
#include <geodesy.h>
#include <angles.h>
#include <headings.h>
#include <logging.h>
#include <math.h>


// Origin
void OriginPointWizard::done() {
    const position_coords origin = position_at_lat_lon(latitudeInput.degrees, longitudeInput.degrees);
    const bool saved = places.setOrigin(origin, PROVIDED);

    screen.message.show(parent, saved ? "Origin set" : "Origin set\nNOT saved", origin);
}


// The origin, typed against: a new one is mostly near it
static bool origin_reference(position_coords *position) {
    const position_p origin = places.origin();
    *position = origin.position;
    return origin.provenance != NOT_SET;
}

bool OriginPointWizard::reference(position_coords *position) const {
    return origin_reference(position);
}

bool DestinationPointWizard::reference(position_coords *position) const {
    return origin_reference(position);
}


// Destination
void DestinationPointWizard::done() {
    const position_coords destination = position_at_lat_lon(latitudeInput.degrees, longitudeInput.degrees);
    const bool saved = places.setDestination(destination, PROVIDED);

    screen.message.show(parent, saved ? "Destination set" : "Destination set\nNOT saved", destination);
}


// The value now: a course, distance, speed or duration that is set, provided or calculated
static bool set_value(const scalar_p &scalar, double *value) {
    *value = scalar.value;
    return scalar.provenance != NOT_SET;
}

// Saves the value set, and says what it is
static void show_set(Page *parent, const char *what, const char *text) {
    char message[MESSAGE_LENGTH];
    const bool saved = save_persistence();
    snprintf(message, sizeof(message), "%s set\n%s%s", what, text, saved ? "" : "\nNOT saved");
    screen.message.show(parent, message);
}


/*
 * The course is typed and shown as the navigator chose, true or magnetic by the variation at the origin (info/magnetic.md),
 * and kept true. Where headings are magnetic and the origin has no variation, it is typed true, and says so
 */
void CourseWizard::printQuestion() {
    double variation = 0;
    const bool magnetic = heading_variation(places.origin(), &variation);
    const bool unknown = !magnetic && heading_reference() == HEADING_MAGNETIC;

    screen.printf("Course, degrees%s\n", magnetic ? " M" : unknown ? " T" : "");

    if (unknown) {
        screen.println("No variation known at");
        screen.println("the origin: true");
    }
}

bool CourseWizard::current(double *value) const {
    double variation = 0;
    heading_variation(places.origin(), &variation);
    const bool set = set_value(Persistence.getCourse(), value);
    *value = fmod(fmod(*value - variation, 360) + 360, 360);

    return set;
}

void CourseWizard::formatValue(char *text, const size_t size, const double value) const {
    double variation = 0;
    const bool magnetic = heading_variation(places.origin(), &variation);
    char bearing[16];

    format_bearing(bearing, sizeof(bearing), value);
    snprintf(text, size, "%s%s", bearing, magnetic ? "M" : heading_reference() == HEADING_MAGNETIC ? "T" : "");
}

void CourseWizard::done() {
    char text[24];
    double variation = 0;
    heading_variation(places.origin(), &variation);
    const double course = fmod(fmod(input + variation, 360) + 360, 360);

    Persistence.setCourse(course, PROVIDED);
    format_heading(text, sizeof(text), course, places.origin());
    show_set(parent, "Course", text);
}


void DistanceWizard::printQuestion() {
    screen.println("Distance, nm");
}

bool DistanceWizard::current(double *value) const {
    return set_value(Persistence.getDistance(), value);
}

void DistanceWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.1f nm", value);
}

void DistanceWizard::done() {
    char text[24];
    Persistence.setDistance(input, PROVIDED);
    formatValue(text, sizeof(text), input);
    show_set(parent, "Distance", text);
}


void SpeedWizard::printQuestion() {
    screen.println("Speed, knots");
}

bool SpeedWizard::current(double *value) const {
    return set_value(Persistence.getSpeed(), value);
}

void SpeedWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.1f kn", value);
}

void SpeedWizard::done() {
    char text[24];
    Persistence.setSpeed(input, PROVIDED);
    formatValue(text, sizeof(text), input);
    show_set(parent, "Speed", text);
}


void DurationWizard::printQuestion() {
    screen.println("Duration, hours");
    screen.println("such as 2.5");
}

bool DurationWizard::current(double *value) const {
    return set_value(Persistence.getDuration(), value);
}

void DurationWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.2f h", value);
}

void DurationWizard::done() {
    char text[24];
    Persistence.setDuration(input, PROVIDED);
    formatValue(text, sizeof(text), input);
    show_set(parent, "Duration", text);
}


// Shows a position with its provenance, or that there is none
static void show_position(Page *parent, const position_p &place, const char *provided, const char *calculated,
                          const char *none) {
    switch (place.provenance) {
        case PROVIDED:
            screen.message.show(parent, provided, place.position);
            break;

        case CALCULATED:
            screen.message.show(parent, calculated, place.position);
            break;

        case NOT_SET:
            screen.message.show(parent, none);
            break;
    }
}


// Shows a scalar and its unit with its provenance, or that there is none. The unit is written as it follows the
// number: " nm" with a space; a null unit makes it a bearing, 045.0°, as a compass reads it
static void show_scalar(Page *parent, const scalar_p &scalar, const char *unit, const char *provided,
                        const char *calculated, const char *none) {
    char value[24];
    char text[MESSAGE_LENGTH];

    if (unit == nullptr) {
        format_heading(value, sizeof(value), scalar.value, places.origin());
    } else {
        snprintf(value, sizeof(value), "%.1f%s", scalar.value, unit);
    }

    switch (scalar.provenance) {
        case PROVIDED:
            snprintf(text, sizeof(text), "%s\n%s", provided, value);
            screen.message.show(parent, text);
            break;

        case CALCULATED:
            snprintf(text, sizeof(text), "%s\n%s", calculated, value);
            screen.message.show(parent, text);
            break;

        case NOT_SET:
            screen.message.show(parent, none);
            break;
    }
}


// The question before clearing a position: what it is; none, the message instead
static bool ask_position(char *text, const size_t size, const position_p &place, const char *what,
                         const char *none) {
    char position[32];

    if (place.provenance == NOT_SET) {
        snprintf(text, size, "%s", none);
        return false;
    }

    format_position(position, sizeof(position), place.position);
    snprintf(text, size, "Clear %s?\n%s", what, position);
    return true;
}

// The question before clearing a value: what it is; none, the message instead
static bool ask_scalar(char *text, const size_t size, const scalar_p &scalar, const char *what, const char *format,
                       const char *none) {
    char value[24];

    if (scalar.provenance == NOT_SET) {
        snprintf(text, size, "%s", none);
        return false;
    }

    snprintf(value, sizeof(value), format, scalar.value);
    snprintf(text, size, "Clear %s,\n%s?", what, value);
    return true;
}

// Saves a value cleared in the record, and says so
static void show_cleared(Page *parent, const char *cleared, const char *notSaved) {
    const bool saved = save_persistence();

    screen.message.show(parent, saved ? cleared : notSaved);
}


void DisplayOrigin::enter() {
    show_position(parent, places.origin(), "Origin", "Calculated origin", "No origin");
}


bool ClearOrigin::ask(char *text, const size_t size) {
    return ask_position(text, size, places.origin(), "the origin", "No origin");
}

void ClearOrigin::act() {
    const bool cleared = places.clearOrigin();
    screen.message.show(parent, cleared ? "Origin cleared" : "Origin\nNOT cleared");
}


void DisplayDestination::enter() {
    show_position(parent, places.destination(), "Destination", "Calculated destination", "No destination");
}


bool ClearDestination::ask(char *text, const size_t size) {
    return ask_position(text, size, places.destination(), "the destination", "No destination");
}

void ClearDestination::act() {
    const bool cleared = places.clearDestination();
    screen.message.show(parent, cleared ? "Destination cleared" : "Destination\nNOT cleared");
}


void DisplayCourse::enter() {
    show_scalar(parent, Persistence.getCourse(), nullptr, "Course", "Calculated course", "No course");
}


bool ClearCourse::ask(char *text, const size_t size) {
    return ask_scalar(text, size, Persistence.getCourse(), "the course", "%05.1f°", "No course");
}

void ClearCourse::act() {
    Persistence.clearCourse();
    show_cleared(parent, "Course cleared", "Course cleared\nNOT saved");
}


void DisplayDistance::enter() {
    show_scalar(parent, Persistence.getDistance(), " nm", "Distance", "Calculated distance", "No distance");
}


bool ClearDistance::ask(char *text, const size_t size) {
    return ask_scalar(text, size, Persistence.getDistance(), "the distance", "%.1f nm", "No distance");
}

void ClearDistance::act() {
    Persistence.clearDistance();
    show_cleared(parent, "Distance cleared", "Distance cleared\nNOT saved");
}


void DisplaySpeed::enter() {
    show_scalar(parent, Persistence.getSpeed(), " kn", "Speed", "Calculated speed", "No speed");
}


bool ClearSpeed::ask(char *text, const size_t size) {
    return ask_scalar(text, size, Persistence.getSpeed(), "the speed", "%.1f kn", "No speed");
}

void ClearSpeed::act() {
    Persistence.clearSpeed();
    show_cleared(parent, "Speed cleared", "Speed cleared\nNOT saved");
}


void DisplayDuration::enter() {
    show_scalar(parent, Persistence.getDuration(), " h", "Duration", "Calculated duration", "No duration");
}


bool ClearDuration::ask(char *text, const size_t size) {
    return ask_scalar(text, size, Persistence.getDuration(), "the duration", "%.2f h", "No duration");
}

void ClearDuration::act() {
    Persistence.clearDuration();
    show_cleared(parent, "Duration cleared", "Duration cleared\nNOT saved");
}


void DisplayOdometer::enter() {
    char text[MESSAGE_LENGTH];
    snprintf(text, sizeof(text), "Odometer\n%.1f nm", Persistence.getOdometer());

    screen.message.show(parent, text);
}


bool ClearOdometer::ask(char *text, const size_t size) {
    const double odometer = Persistence.getOdometer();
    snprintf(text, size, odometer == 0 ? "The odometer\nis at zero" : "Clear the odometer,\n%.1f nm?", odometer);
    return odometer != 0;
}

void ClearOdometer::act() {
    Persistence.setOdometer(0);
    show_cleared(parent, "Odometer cleared", "Odometer cleared\nNOT saved");
}


void TravelToDestination::enter() {
    const position_p destination = places.destination();
    const travel_t travel = travel_to_destination(places.origin(), destination);
    char text[MESSAGE_LENGTH];

    if (!travel.travelled) {
        snprintf(text, sizeof(text), "Nothing travelled%s%s", travel.originMissing ? "\nNo origin set" : "",
                 travel.destinationMissing ? "\nNo destination set" : "");
        screen.message.show(parent, text);
        return;
    }

    // The destination reached is the origin now, and no longer a destination
    const bool moved = places.setOrigin(destination.position, destination.provenance) && places.clearDestination();

    snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\nOrigin now%s", travel.leg, travel.odometer,
             travel.saved && moved ? "" : "\nNOT saved");
    screen.message.show(parent, text, destination.position);
}


// ************** Value pages

// Where a value came from, as the line under its name says it
static const char *provenance_word(const provenance_option provenance) {
    return provenance == PROVIDED ? "set" : provenance == CALCULATED ? "calculated" : "not set";
}

uint8_t PlaceValue::describe() {
    const position_p place = origin ? places.origin() : places.destination();

    if (place.provenance == NOT_SET) {
        screen.printf("No %s\n", origin ? "origin" : "destination");
        return 1;
    }

    char position[32];
    char variation[24];
    format_position(position, sizeof(position), place.position);
    format_variation(variation, sizeof(variation), place);
    screen.printf("%s, %s\n", name, provenance_word(place.provenance));
    screen.println(position);
    screen.printf("Variation %s\n", variation);
    return 4;
}

uint8_t ScalarValue::describe() {
    const scalar_p value = kind == COURSE ? Persistence.getCourse() : kind == SPEED ? Persistence.getSpeed() :
                           kind == DISTANCE ? Persistence.getDistance() : Persistence.getDuration();

    if (value.provenance == NOT_SET) {
        screen.printf("No %s\n", kind == COURSE ? "course" : kind == SPEED ? "speed" : kind == DISTANCE ? "distance" :
                                  "duration");
        return 1;
    }

    char text[24];

    if (kind == COURSE) {
        format_heading(text, sizeof(text), value.value, places.origin());
    } else {
        snprintf(text, sizeof(text), kind == DURATION ? "%.2f h" : kind == SPEED ? "%.1f kn" : "%.1f nm", value.value);
    }

    screen.printf("%s, %s\n", name, provenance_word(value.provenance));
    screen.println(text);
    return 2;
}

uint8_t OdometerValue::describe() {
    screen.println("Odometer");
    screen.printf("%.1f nm\n", Persistence.getOdometer());
    return 2;
}


// ************** Headings

static const char *heading_reference_name(const heading_reference_t reference) {
    return reference == HEADING_MAGNETIC ? "magnetic" : "true";
}

void HeadingsChoice::enter() {
    draw();
}

void HeadingsChoice::draw() {
    char variation[24];
    format_variation(variation, sizeof(variation), places.origin());

    screen.clearScreen();
    screen.printf("Headings: %s\n", heading_reference_name(heading_reference()));
    screen.println("1: True");
    screen.println("2: Magnetic");
    screen.println();

    if (places.origin().provenance == NOT_SET) {
        screen.print("No origin: no\nvariation");
    } else {
        screen.printf("Variation at the\norigin %s", variation);
    }

    screen.update();
}

bool HeadingsChoice::notifyCharacter(const char c) {
    const bool chosen = c >= '1' && c < '1' + HEADING_REFERENCES;

    if (!chosen) {
        return false;
    }

    const heading_reference_t reference = (heading_reference_t) (c - '1');
    Persistence.setHeadingReference(reference);
    const bool saved = save_persistence();

    if (!saved) {
        LOG_ERROR("ER0802", "The heading reference could not be saved");
    }

    LOG_STATUS("Headings shown and typed %s", heading_reference_name(reference));
    draw();
    return false;
}
