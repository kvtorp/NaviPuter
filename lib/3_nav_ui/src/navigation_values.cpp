#include "navigation_values.h"
#include <navigation.h>
#include <persistence.h>


// Origin
void OriginPointWizard::done() {
    Persistence.setOriginLatLon(latitudeInput.degrees, longitudeInput.degrees, PROVIDED);

    const bool saved = save_persistence();
    const position_p origin = Persistence.getOrigin();

    screen.message.show(parent, saved ? "Origin set" : "Origin set\nnot saved", origin.position);
}


// Destination
void DestinationPointWizard::done() {
    Persistence.setDestinationLatLon(latitudeInput.degrees, longitudeInput.degrees, PROVIDED);

    const bool saved = save_persistence();
    const position_p destination = Persistence.getDestination();

    screen.message.show(parent, saved ? "Destination set" : "Destination set\nnot saved", destination.position);
}


void CourseWizard::printQuestion() {
    screen.canvas->println("Enter Course");
}


void CourseWizard::done() {
    Persistence.setCourse(input, PROVIDED);
    save_persistence();

    leave();
}


void DistanceWizard::printQuestion() {
    screen.canvas->println("Enter Distance");
}


void DistanceWizard::done() {
    Persistence.setDistance(input, PROVIDED);
    save_persistence();

    leave();
}


void SpeedWizard::printQuestion() {
    screen.canvas->println("Enter Speed, knots");
}


void SpeedWizard::done() {
    Persistence.setSpeed(input, PROVIDED);
    save_persistence();

    leave();
}


void DurationWizard::printQuestion() {
    screen.canvas->println("Enter Duration");
    screen.canvas->println("hours, such as 2.5");
}


void DurationWizard::done() {
    Persistence.setDuration(input, PROVIDED);
    save_persistence();

    leave();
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
// number: " nm" with a space, "°" without
static void show_scalar(Page *parent, const scalar_p &scalar, const char *unit, const char *provided,
                        const char *calculated, const char *none) {
    char text[MESSAGE_LENGTH];

    switch (scalar.provenance) {
        case PROVIDED:
            snprintf(text, sizeof(text), "%s\n%.1f%s", provided, scalar.value, unit);
            screen.message.show(parent, text);
            break;

        case CALCULATED:
            snprintf(text, sizeof(text), "%s\n%.1f%s", calculated, scalar.value, unit);
            screen.message.show(parent, text);
            break;

        case NOT_SET:
            screen.message.show(parent, none);
            break;
    }
}


// Saves a value cleared in the record, and says so
static void show_cleared(Page *parent, const char *cleared, const char *notSaved) {
    const bool saved = save_persistence();

    screen.message.show(parent, saved ? cleared : notSaved);
}


void DisplayOrigin::enter() {
    show_position(parent, Persistence.getOrigin(), "Origin", "Calculated Origin", "No Origin");
}


void ClearOrigin::enter() {
    Persistence.clearOrigin();
    show_cleared(parent, "Cleared origin", "Cleared origin\nnot saved");
}


void DisplayDestination::enter() {
    show_position(parent, Persistence.getDestination(), "Destination", "Calculated Destination", "No Destination");
}


void ClearDestination::enter() {
    Persistence.clearDestination();
    show_cleared(parent, "Cleared destination", "Cleared destination\nnot saved");
}


void DisplayCourse::enter() {
    show_scalar(parent, Persistence.getCourse(), "°", "Course", "Calculated Course", "No Course");
}


void ClearCourse::enter() {
    Persistence.clearCourse();
    show_cleared(parent, "Cleared course", "Cleared course\nnot saved");
}


void DisplayDistance::enter() {
    show_scalar(parent, Persistence.getDistance(), " nm", "Distance", "Calculated Distance", "No Distance");
}


void ClearDistance::enter() {
    Persistence.clearDistance();
    show_cleared(parent, "Cleared distance", "Cleared distance\nnot saved");
}


void DisplaySpeed::enter() {
    show_scalar(parent, Persistence.getSpeed(), " kn", "Speed", "Calculated Speed", "No Speed");
}


void ClearSpeed::enter() {
    Persistence.clearSpeed();
    show_cleared(parent, "Cleared speed", "Cleared speed\nnot saved");
}


void DisplayDuration::enter() {
    show_scalar(parent, Persistence.getDuration(), " h", "Duration", "Calculated Duration", "No Duration");
}


void ClearDuration::enter() {
    Persistence.clearDuration();
    show_cleared(parent, "Cleared duration", "Cleared duration\nnot saved");
}


void DisplayOdometer::enter() {
    char text[MESSAGE_LENGTH];
    snprintf(text, sizeof(text), "Odometer\n%.1f nm", Persistence.getOdometer());

    screen.message.show(parent, text);
}


void ClearOdometer::enter() {
    Persistence.setOdometer(0);
    show_cleared(parent, "Cleared odometer", "Cleared odometer\nnot saved");
}


void TravelToDestination::enter() {
    const travel_t travel = travel_to_destination();
    char text[MESSAGE_LENGTH];

    if (!travel.travelled) {
        snprintf(text, sizeof(text), "Nothing travelled%s%s", travel.originMissing ? "\nNo Origin set" : "",
                 travel.destinationMissing ? "\nNo Destination set" : "");
        screen.message.show(parent, text);
        return;
    }

    snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\n%s", travel.leg, travel.odometer,
             travel.saved ? "Origin now" : "Not saved, origin");
    screen.message.show(parent, text, Persistence.getOrigin().position);
}
