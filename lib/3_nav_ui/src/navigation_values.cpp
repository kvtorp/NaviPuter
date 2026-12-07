#include "navigation_values.h"
#include <navigation.h>
#include <persistence.h>
#include <places.h>
#include <geodesy.h>


// Origin
void OriginPointWizard::done() {
    const position_coords origin = position_at_lat_lon(latitudeInput.degrees, longitudeInput.degrees);
    const bool saved = places.setOrigin(origin, PROVIDED);

    screen.message.show(parent, saved ? "Origin set" : "Origin set\nnot saved", origin);
}


// Destination
void DestinationPointWizard::done() {
    const position_coords destination = position_at_lat_lon(latitudeInput.degrees, longitudeInput.degrees);
    const bool saved = places.setDestination(destination, PROVIDED);

    screen.message.show(parent, saved ? "Destination set" : "Destination set\nnot saved", destination);
}


void CourseWizard::printQuestion() {
    screen.println("Enter Course");
}


void CourseWizard::done() {
    Persistence.setCourse(input, PROVIDED);
    save_persistence();

    leave();
}


void DistanceWizard::printQuestion() {
    screen.println("Enter Distance");
}


void DistanceWizard::done() {
    Persistence.setDistance(input, PROVIDED);
    save_persistence();

    leave();
}


void SpeedWizard::printQuestion() {
    screen.println("Enter Speed, knots");
}


void SpeedWizard::done() {
    Persistence.setSpeed(input, PROVIDED);
    save_persistence();

    leave();
}


void DurationWizard::printQuestion() {
    screen.println("Enter Duration");
    screen.println("hours, such as 2.5");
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
    show_position(parent, places.origin(), "Origin", "Calculated Origin", "No Origin");
}


void ClearOrigin::enter() {
    const bool cleared = places.clearOrigin();
    screen.message.show(parent, cleared ? "Cleared origin" : "Origin\nNOT cleared");
}


void DisplayDestination::enter() {
    show_position(parent, places.destination(), "Destination", "Calculated Destination", "No Destination");
}


void ClearDestination::enter() {
    const bool cleared = places.clearDestination();
    screen.message.show(parent, cleared ? "Cleared destination" : "Destination\nNOT cleared");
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
    const position_p destination = places.destination();
    const travel_t travel = travel_to_destination(places.origin(), destination);
    char text[MESSAGE_LENGTH];

    if (!travel.travelled) {
        snprintf(text, sizeof(text), "Nothing travelled%s%s", travel.originMissing ? "\nNo Origin set" : "",
                 travel.destinationMissing ? "\nNo Destination set" : "");
        screen.message.show(parent, text);
        return;
    }

    // The destination reached is the origin now, and no longer a destination
    const bool moved = places.setOrigin(destination.position, destination.provenance) && places.clearDestination();

    snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\n%s", travel.leg, travel.odometer,
             travel.saved && moved ? "Origin now" : "Not saved, origin");
    screen.message.show(parent, text, destination.position);
}
