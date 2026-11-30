#include "calculations.h"
#include "navigation_values.h"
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


void LoxoDestinationCalculation::enter() {
    screen.clearScreen();

    calculateLoxoDest(true);

    screen.update();
}


void LoxoDistanceCalculation::enter() {
    screen.clearScreen();

    calculateLoxoCourseDist(true);

    screen.update();
}


void CourseOffsetCalculation::enter() {
    screen.clearScreen();

    calculateLoxoCourseDist(false);
    calculateCourseOffset(true);

    screen.update();
}


void OffsetDistanceWizard::printQuestion() {
    screen.canvas->println("Enter Distance to");
    screen.canvas->println("pass Destination by");
}


void OffsetDistanceWizard::done() {
    CourseOffset.distance.value = input;
    CourseOffset.distance.provenance = PROVIDED;

    leave();
}


void OffsetDirectionWizard::enter() {
    screen.clearScreen();
    screen.canvas->println("Choose side");
    screen.canvas->println("0: Pass by Starboard");
    screen.canvas->println("1: Pass by Port");
    screen.update();
}


bool OffsetDirectionWizard::notifyCharacter(const char c) {
    switch (c) {
        case '0':
            CourseOffset.direction.value = 1;
            CourseOffset.direction.provenance = PROVIDED;
            leave();
            break;

        case '1':
            CourseOffset.direction.value = -1;
            CourseOffset.direction.provenance = PROVIDED;
            leave();
            break;
    }

    return false;
}


CourseOffsetCalculationWizard::CourseOffsetCalculationWizard()
    : WizardBase("Calculate Offset"), originWizard(new OriginPointWizard()),
      destinationWizard(new DestinationPointWizard()) {
}


void CourseOffsetCalculationWizard::enter() {
    // The offset only shapes one course
    CourseOffset = course_offset_t{};
    asked = NO_STEP;

    askNext();
}


void CourseOffsetCalculationWizard::resume() {
    askNext();
}


// The first value still missing, or the calculation when none is
CourseOffsetCalculationWizard::step_t CourseOffsetCalculationWizard::missingStep() const {
    if (Persistence.getOrigin().provenance == NOT_SET) {
        return ORIGIN;
    }

    if (Persistence.getDestination().provenance == NOT_SET) {
        return DESTINATION;
    }

    if (CourseOffset.distance.provenance == NOT_SET) {
        return OFFSET_DISTANCE;
    }

    if (CourseOffset.direction.provenance == NOT_SET) {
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
