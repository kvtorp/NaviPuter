#include "calculations.h"
#include <angles.h>
#include <geodesy.h>
#include <persistence.h>


course_offset_t CourseOffset;


void LoxoCalculationBase::calculateLoxoCourseDist(bool verbose) {
    const position_p origin = Persistence.getOrigin();
    const position_p destination = Persistence.getDestination();
    const bool originMissing = origin.provenance == NOT_SET;
    const bool destinationMissing = destination.provenance == NOT_SET;

    if (originMissing && verbose) {
        screen.canvas->println("No Origin set");
    }
    if (destinationMissing && verbose) {
        screen.canvas->println("No Destination set");
    }

    if (originMissing || destinationMissing) {
        return;
    }

    // User provided wins over calculated, speed wins over duration
    const scalar_p speed = Persistence.getSpeed();
    const scalar_p duration = Persistence.getDuration();
    bool hasSpeed = (speed.provenance == PROVIDED) && speed.value > 0;
    bool hasDuration = (duration.provenance == PROVIDED) && duration.value > 0;

    if (!hasSpeed && !hasDuration) {
        hasSpeed = (speed.provenance == CALCULATED) && speed.value > 0;
        hasDuration = (duration.provenance == CALCULATED) && duration.value > 0;
    }

    if (hasSpeed && hasDuration) {
        hasDuration = false;
    }

    double course = 0;
    double distance = 0;
    loxodrome_course_distance(origin.position, destination.position, &course, &distance);

    Persistence.setDistance(distance, CALCULATED);
    Persistence.setCourse(course, CALCULATED);

    if (verbose) {
        screen.canvas->print("Course: ");
        screen.canvas->print(course, 1);
        screen.canvas->println(" deg");
        screen.canvas->print("Distance: ");
        screen.canvas->print(distance, 1);
        screen.canvas->println(" nm");
    }

    if (hasSpeed) {
        const double hoursUnderway = distance / speed.value;
        Persistence.setDuration(hoursUnderway, CALCULATED);

        double work = hoursUnderway + (0.5 / 60);
        int hours = work;
        work = work - hours;
        int minutes = 60 * work;

        if (verbose) {
            screen.canvas->print("Time: ");
            screen.printTime(hours, minutes);
        }
    }

    if (hasDuration) {
        const double knots = distance / duration.value;
        Persistence.setSpeed(knots, CALCULATED);

        if (verbose) {
            screen.canvas->print("Speed: ");
            screen.printScalar(knots);
        }
    }

    const bool saved = save_persistence();

    if (!saved && verbose) {
        screen.canvas->println("Not saved");
    }
}


void LoxoCalculationBase::calculateLoxoDest(bool verbose) {
    const position_p origin = Persistence.getOrigin();
    const scalar_p course = Persistence.getCourse();
    const scalar_p speed = Persistence.getSpeed();
    const scalar_p duration = Persistence.getDuration();
    scalar_p distance = Persistence.getDistance();

    const bool originMissing = origin.provenance == NOT_SET;
    const bool courseMissing = course.provenance == NOT_SET;
    const bool distanceMissing = (distance.provenance == NOT_SET || distance.value == 0) && (
                                     speed.provenance == NOT_SET || speed.value == 0 ||
                                     duration.provenance == NOT_SET || duration.value == 0);

    if (originMissing && verbose) {
        screen.canvas->println("No Origin set");
    }

    if (courseMissing && verbose) {
        screen.canvas->println("No Course set");
    }

    if (distanceMissing && verbose) {
        screen.canvas->println("No Distance set");
    }

    if (originMissing || courseMissing || distanceMissing) {
        return;
    }

    if (distance.provenance == NOT_SET || distance.value == 0) {
        distance.value = speed.value * duration.value;
        Persistence.setDistance(distance.value, CALCULATED);
    }

    const position_coords destination = loxodrome_destination(origin.position, course.value, distance.value);
    Persistence.setDestinationLatLon(destination.latitude, destination.longitude, CALCULATED);

    const bool saved = save_persistence();

    if (verbose) {
        screen.canvas->println("Destination:");
        screen.printPosition(destination);
    }

    if (!saved && verbose) {
        screen.canvas->println("Not saved");
    }
}


void LoxoCalculationBase::calculateCourseOffset(bool verbose) {
    const scalar_p course = Persistence.getCourse();
    const scalar_p distance = Persistence.getDistance();

    // Already inside the circle to stay out of: no course passes at that distance. The course
    // just calculated heads straight for the destination, so it is cleared rather than left to steer
    if (CourseOffset.distance.value >= distance.value) {
        if (verbose) {
            screen.canvas->println("ALREADY WITHIN");
            screen.canvas->printf("%.1f nm of Destination\n", CourseOffset.distance.value);
            screen.canvas->printf("Distance %.1f nm\n", distance.value);
            screen.canvas->println("No course set");
        }

        Persistence.clearCourse();
        CourseOffset = course_offset_t{};

        const bool saved = save_persistence();

        if (!saved && verbose) {
            screen.canvas->println("Not saved");
        }
        return;
    }

    const double courseOffset = rad2deg(asin(CourseOffset.distance.value / distance.value));
    const double newCourse = normalise_course(course.value + CourseOffset.direction.value * courseOffset);

    if (verbose) {
        screen.canvas->print("Base course: ");
        screen.printScalar(course.value);
        screen.canvas->println();
        screen.canvas->print("Course offset: ");
        screen.printScalar(courseOffset);
        screen.canvas->println();
    }

    Persistence.setCourse(newCourse, CALCULATED);

    if (verbose) {
        screen.canvas->print("New course: ");
        screen.printScalar(newCourse);
    }

    // The offset only shapes this course: once it is set, the next offset is asked for afresh
    Persistence.clearDestination();
    CourseOffset = course_offset_t{};

    const bool saved = save_persistence();

    if (!saved && verbose) {
        screen.canvas->println();
        screen.canvas->println("Not saved");
    }
}


void LoxoDestinationCalculation::display() {
    keys.setListener(this);
    screen.clearScreen();

    calculateLoxoDest(true);

    screen.update();
}


void LoxoDistanceCalculation::display() {
    keys.setListener(this);
    screen.clearScreen();

    calculateLoxoCourseDist(true);

    screen.update();
}


void CourseOffsetCalculation::display() {
    keys.setListener(this);
    screen.clearScreen();

    calculateLoxoCourseDist(false);
    calculateCourseOffset(true);

    screen.update();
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
