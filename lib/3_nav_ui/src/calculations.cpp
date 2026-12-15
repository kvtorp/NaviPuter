#include "calculations.h"
#include <persistence.h>
#include <places.h>


// The values a calculation could not do without, a line each
static void print_missing(const bool missing, const char *line) {
    if (missing) {
        screen.println(line);
    }
}


static void print_not_saved(const bool saved) {
    if (!saved) {
        screen.println("Not saved");
    }
}


// Hours as h:mm, rounded to the minute
static void print_duration(const double hours) {
    const long minutes = lround(hours * 60);

    screen.printTime((int) (minutes / 60), (int) (minutes % 60));
}


void LoxoDistanceCalculation::enter() {
    screen.clearScreen();

    const course_distance_t result = calculate_course_distance(places.origin(), places.destination());

    print_missing(result.originMissing, "No Origin set");
    print_missing(result.destinationMissing, "No Destination set");

    if (!result.calculated) {
        screen.update();
        return;
    }

    screen.printf("Course: %.1f°\n", result.course);
    screen.printf("Distance: %.1f nm\n", result.distance);

    if (result.durationCalculated) {
        screen.print("Time: ");
        print_duration(result.duration);
    }

    if (result.speedCalculated) {
        screen.printf("Speed: %.1f kn\n", result.speed);
    }

    print_not_saved(result.saved);
    screen.update();
}


void LoxoDestinationCalculation::enter() {
    screen.clearScreen();

    const destination_t result = calculate_destination(places.origin());

    print_missing(result.originMissing, "No Origin set");
    print_missing(result.courseMissing, "No Course set");
    print_missing(result.distanceMissing, "No Distance set");
    print_missing(result.poleReached, "Course reaches pole");

    if (!result.calculated) {
        screen.update();
        return;
    }

    const bool kept = places.setDestination(result.destination, CALCULATED);

    screen.println("Destination:");
    screen.printPosition(result.destination);
    print_not_saved(result.saved && kept);
    screen.update();
}


void CourseOffsetCalculation::enter() {
    screen.clearScreen();

    const course_offset_result_t result = calculate_course_offset(*offset, places.origin(), places.destination());
    const bool cleared = !result.destinationPassed || places.clearDestination();

    print_missing(result.toDestination.originMissing, "No Origin set");
    print_missing(result.toDestination.destinationMissing, "No Destination set");

    if (!result.toDestination.calculated) {
        screen.update();
        return;
    }

    if (result.within) {
        screen.println("ALREADY WITHIN");
        screen.printf("%.1f nm of Destination\n", offset->distance.value);
        screen.printf("Distance %.1f nm\n", result.toDestination.distance);
        screen.println("No course set");
        print_not_saved(result.saved);
        screen.update();
        return;
    }

    screen.printf("Base course: %.1f°\n", result.toDestination.course);
    screen.printf("Course offset: %.1f°\n", result.offset);
    screen.printf("New course: %.1f°\n", result.course);
    print_not_saved(result.saved && cleared);
    screen.update();
}


void OffsetDistanceWizard::printQuestion() {
    screen.println("Distance to pass");
    screen.println("Destination by, nm");
}

void OffsetDistanceWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.1f nm", value);
}


void OffsetDistanceWizard::done() {
    offset->distance.value = input;
    offset->distance.provenance = PROVIDED;

    leave();
}


void OffsetDirectionWizard::enter() {
    screen.clearScreen();
    screen.println("Choose side");
    screen.println("1: Pass by Port");
    screen.println("0: Pass by Starboard");
    screen.update();
}


bool OffsetDirectionWizard::notifyCharacter(const char c) {
    switch (c) {
        case '0':
            offset->direction.value = 1;
            offset->direction.provenance = PROVIDED;
            leave();
            break;

        case '1':
            offset->direction.value = -1;
            offset->direction.provenance = PROVIDED;
            leave();
            break;
    }

    return false;
}


void CourseOffsetCalculationWizard::enter() {
    // The offset only shapes one course
    offset = course_offset_t{};
    asked = NO_STEP;

    askNext();
}


void CourseOffsetCalculationWizard::resume() {
    askNext();
}


// The first value still missing, or the calculation when none is
CourseOffsetCalculationWizard::step_t CourseOffsetCalculationWizard::missingStep() const {
    if (places.origin().provenance == NOT_SET) {
        return ORIGIN;
    }

    if (places.destination().provenance == NOT_SET) {
        return DESTINATION;
    }

    if (offset.distance.provenance == NOT_SET) {
        return OFFSET_DISTANCE;
    }

    if (offset.direction.provenance == NOT_SET) {
        return OFFSET_DIRECTION;
    }

    return CALCULATION;
}


void CourseOffsetCalculationWizard::askNext() {
    const step_t step = missingStep();

    // The step just asked for came back without its value: Esc, or not a valid entry
    if (step == asked) {
        leave();
        return;
    }

    asked = step;

    switch (step) {
        case ORIGIN:
            originWizard->open(this);
            break;

        case DESTINATION:
            destinationWizard->open(this);
            break;

        case OFFSET_DISTANCE:
            distanceWizard.open(this);
            break;

        case OFFSET_DIRECTION:
            directionWizard.open(this);
            break;

        case CALCULATION:
            // The result shows until a key is pressed, then back where the wizard was opened
            calculation.open(parent);
            break;

        case NO_STEP:
            break;
    }
}
