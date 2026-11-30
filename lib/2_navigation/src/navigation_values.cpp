#include "navigation_values.h"
#include <persistence.h>


// Origin
void OriginPointWizard::done() {
    Persistence.setOriginLatLon(latIn->latitude, lonIn->longitude, PROVIDED);

    const bool saved = save_persistence();
    const position_p origin = Persistence.getOrigin();

    screen.message.setMessage(saved ? "Origin set" : "Origin set\nnot saved");
    screen.message.setPosition(&origin.position);
    screen.message.setParent(parent);
    screen.message.display();
}


// Destination
void DestinationPointWizard::done() {
    Persistence.setDestinationLatLon(latIn->latitude, lonIn->longitude, PROVIDED);

    const bool saved = save_persistence();
    const position_p destination = Persistence.getDestination();

    screen.message.setMessage(saved ? "Destination set" : "Destination set\nnot saved");
    screen.message.setPosition(&destination.position);
    screen.message.setParent(parent);
    screen.message.display();
}


void CourseWizard::display() {
    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Enter Course");
    screen.update();
}


void CourseWizard::done() {
    input = keys.getInputAsDouble();
    keys.clearPrompt();
    Persistence.setCourse(input, PROVIDED);
    save_persistence();

    parent->display();
}


void DistanceWizard::display() {
    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Enter Distance");
    screen.update();
}


void DistanceWizard::done() {
    input = keys.getInputAsDouble();
    keys.clearPrompt();
    Persistence.setDistance(input, PROVIDED);
    save_persistence();

    parent->display();
}


// Shows a position with its provenance, or that there is none
static void show_position(KeyboardListener *parent, const position_p &place, const char *provided,
                          const char *calculated, const char *none) {
    switch (place.provenance) {
        case PROVIDED:
            screen.message.setMessage(provided);
            screen.message.setPosition(&place.position);
            break;

        case CALCULATED:
            screen.message.setMessage(calculated);
            screen.message.setPosition(&place.position);
            break;

        case NOT_SET:
            screen.message.setMessage(none);
            break;
    }

    screen.message.setParent(parent);
    screen.message.display();
}


// Shows a scalar with its provenance, or that there is none
static void show_scalar(KeyboardListener *parent, const scalar_p &scalar, const char *provided,
                        const char *calculated, const char *none) {
    switch (scalar.provenance) {
        case PROVIDED:
            screen.message.setMessage(provided);
            screen.message.setScalar(&scalar.value);
            break;

        case CALCULATED:
            screen.message.setMessage(calculated);
            screen.message.setScalar(&scalar.value);
            break;

        case NOT_SET:
            screen.message.setMessage(none);
            break;
    }

    screen.message.setParent(parent);
    screen.message.display();
}


// Saves a value cleared in the record, and says so
static void show_cleared(KeyboardListener *parent, const char *cleared, const char *notSaved) {
    const bool saved = save_persistence();

    screen.message.setMessage(saved ? cleared : notSaved);
    screen.message.setParent(parent);
    screen.message.display();
}


void DisplayOrigin::display() {
    show_position(parent, Persistence.getOrigin(), "Origin", "Calculated Origin", "No Origin");
}


void ClearOrigin::display() {
    Persistence.clearOrigin();
    show_cleared(parent, "Cleared origin", "Cleared origin\nnot saved");
}


void DisplayDestination::display() {
    show_position(parent, Persistence.getDestination(), "Destination", "Calculated Destination", "No Destination");
}


void ClearDestination::display() {
    Persistence.clearDestination();
    show_cleared(parent, "Cleared destination", "Cleared destination\nnot saved");
}


void DisplayCourse::display() {
    show_scalar(parent, Persistence.getCourse(), "Course", "Calculated Course", "No Course");
}


void ClearCourse::display() {
    Persistence.clearCourse();
    show_cleared(parent, "Cleared course", "Cleared course\nnot saved");
}


void DisplayDistance::display() {
    show_scalar(parent, Persistence.getDistance(), "Distance", "Calculated Distance", "No Distance");
}


void ClearDistance::display() {
    Persistence.clearDistance();
    show_cleared(parent, "Cleared distance", "Cleared distance\nnot saved");
}
