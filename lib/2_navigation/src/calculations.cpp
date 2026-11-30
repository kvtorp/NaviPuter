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


void OffsetDistanceWizard::display() {
    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Enter Distance to");
    screen.canvas->println("pass Destination by");
    screen.update();
}


void OffsetDistanceWizard::done() {
    input = keys.getInputAsDouble();
    keys.clearPrompt();
    CourseOffset.distance.value = input;
    CourseOffset.distance.provenance = PROVIDED;

    parent->display();
}


void OffsetDirectionWizard::display() {
    keys.setListener(this);
    keys.clearPrompt();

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
            parent->display();
            break;

        case '1':
            CourseOffset.direction.value = -1;
            CourseOffset.direction.provenance = PROVIDED;
            parent->display();
            break;
    }

    return false;
}


void OffsetDirectionWizard::notifyEsc() {}


void OffsetDirectionWizard::notifyTab() {}


void OffsetDirectionWizard::notifyDel() {}


void OffsetDirectionWizard::notifyEnter() {}


CourseOffsetCalculationWizard::CourseOffsetCalculationWizard(): WizardBase("Calculate Offset") {
    CourseOffset = course_offset_t{};
}


void CourseOffsetCalculationWizard::display() {
    KeyboardListener *wizard = nullptr;

    if (Persistence.getOrigin().provenance == NOT_SET) {
        wizard = new OriginPointWizard();
        wizard->setParent(this);
        wizard->display();
        return;
    }

    if (Persistence.getDestination().provenance == NOT_SET) {
        wizard = new DestinationPointWizard();
        wizard->setParent(this);
        wizard->display();
        return;
    }

    if (CourseOffset.distance.provenance == NOT_SET) {
        wizard = new OffsetDistanceWizard();
        wizard->setParent(this);
        wizard->display();
        return;
    }

    if (CourseOffset.direction.provenance == NOT_SET) {
        wizard = new OffsetDirectionWizard();
        wizard->setParent(this);
        wizard->display();
        return;
    }

    wizard = new CourseOffsetCalculation();
    wizard->setParent(this->parent);
    wizard->display();
}
