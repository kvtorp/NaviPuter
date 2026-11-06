#include "calculations.h"
#include "positions.h"
#include "angles.h"



void LoxoCalculationBase::calculateLoxoCourseDist(bool verbose) {
    bool originMissing = (Positions.origin.provenance == NOT_SET);
    bool destinationMissing = (Positions.destination.provenance == NOT_SET);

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
    bool hasSpeed = (Positions.speed.provenance == PROVIDED) && Positions.speed.value > 0;
    bool hasDuration = (Positions.duration.provenance == PROVIDED) && Positions.duration.value > 0;

    if (!hasSpeed && !hasDuration) {
        hasSpeed = (Positions.speed.provenance == CALCULATED) && Positions.speed.value > 0;
        hasDuration = (Positions.duration.provenance == CALCULATED) && Positions.duration.value > 0;
    }

    if (hasSpeed && hasDuration) {
        hasDuration = false;
    }

    double averageLatitudeCosine = cos(
        deg2rad((Positions.origin.position.latitude + Positions.destination.position.latitude) / 2));
    double latitudeDistance = 60.0 * (Positions.destination.position.latitude - Positions.origin.position.latitude);
    double deltaLongitude = Positions.destination.position.longitude - Positions.origin.position.longitude;

    if (deltaLongitude > 180.0) {
        deltaLongitude = deltaLongitude - 360.0;
    }
    if (deltaLongitude < -180.0) {
        deltaLongitude = deltaLongitude + 360.0;
    }

    double longitudeDistance = 60 * averageLatitudeCosine * deltaLongitude;

    Positions.distance.value = sqrt(latitudeDistance * latitudeDistance + longitudeDistance * longitudeDistance);
    Positions.distance.provenance = CALCULATED;

    Positions.setCalculatedCourse(crs_ang(rad2deg(atan2(latitudeDistance, longitudeDistance))));

    if (verbose) {
        screen.canvas->print("Course: ");
        screen.canvas->print(Positions.course.value, 1);
        screen.canvas->println(" deg");
        screen.canvas->print("Distance: ");
        screen.canvas->print(Positions.distance.value, 1);
        screen.canvas->println(" nm");
    }

    if (hasSpeed) {
        Positions.duration.value = Positions.distance.value / Positions.speed.value;
        Positions.duration.provenance = CALCULATED;

        double work = Positions.duration.value + (0.5 / 60);
        int hours = work;
        work = work - hours;
        int minutes = 60 * work;

        if (verbose) {
            screen.canvas->print("Time: ");
            screen.printTime(hours, minutes);
        }
    }

    if (hasDuration) {
        Positions.speed.value = Positions.distance.value / Positions.duration.value;
        Positions.speed.provenance = CALCULATED;

        double work = Positions.speed.value + 0.05;

        if (verbose) {
            screen.canvas->print("Speed: ");
            screen.printScalar(Positions.speed.value);
        }
    }

    Positions.save();
}


void LoxoCalculationBase::calculateLoxoDest(bool verbose) {
    bool originMissing = (Positions.origin.provenance == NOT_SET);
    bool courseMissing = (Positions.course.provenance == NOT_SET);
    bool distanceMissing = (Positions.distance.provenance == NOT_SET || Positions.distance.value == 0) && (
                               Positions.speed.provenance == NOT_SET || Positions.speed.value == 0 || Positions.duration
                               .provenance == NOT_SET || Positions.duration.value == 0);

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

    double angle;
    double latitudeDifference;
    double longitudeDifference;
    double averageLatitudeCosine;

    if (Positions.distance.provenance == NOT_SET || Positions.distance.value == 0) {
        Positions.distance.value = Positions.speed.value * Positions.duration.value;
        Positions.distance.provenance = CALCULATED;
    }

    angle = deg2rad(crs_ang(Positions.course.value));
    latitudeDifference = Positions.distance.value * sin(angle) / 60.0;

    Positions.destination.position.latitude = Positions.origin.position.latitude + latitudeDifference;
    averageLatitudeCosine = cos(
        deg2rad((Positions.origin.position.latitude + Positions.destination.position.latitude) / 2));

    longitudeDifference = Positions.distance.value * cos(angle) / (60 * averageLatitudeCosine);
    Positions.destination.position.longitude = Positions.origin.position.longitude + longitudeDifference;

    Positions.save();

    if (verbose) {
        screen.canvas->println("Destination:");
        screen.printPosition(Positions.destination.position);
    }
}


void LoxoCalculationBase::calculateCourseOffset(bool verbose) {
    double courseOffset = rad2deg(asin(Positions.offsetDistance.value / Positions.distance.value));

    if (verbose) {
        screen.canvas->print("Base course: ");
        screen.printScalar(Positions.course.value);
        screen.canvas->println();
        screen.canvas->print("Course offset: ");
        screen.printScalar(courseOffset);
        screen.canvas->println();
    }

    Positions.setCalculatedCourse(Positions.course.value + Positions.offsetDirection.value * courseOffset);

    if (verbose) {
        screen.canvas->print("New course: ");
        screen.printScalar(Positions.course.value);
    }

    Positions.clearDestination();
    Positions.save();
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

void DisplayOrigin::display() {
    switch (Positions.origin.provenance) {
        case PROVIDED:
            screen.message.setMessage("Origin");
            screen.message.setPosition(&Positions.origin.position);
            break;

        case CALCULATED:
            screen.message.setMessage("Calculated Origin");
            screen.message.setPosition(&Positions.origin.position);
            break;

        case NOT_SET:
            screen.message.setMessage("No Origin");
            break;
    }

    screen.message.setParent(this->parent);
    screen.message.display();
}

void ClearOrigin::display() {
    Positions.clearOrigin();
    screen.message.setMessage("Cleared origin");
    screen.message.setParent(this->parent);
    screen.message.display();
}

void DisplayDestination::display() {
    switch (Positions.destination.provenance) {
        case PROVIDED:
            screen.message.setMessage("Destination");
            screen.message.setPosition(&Positions.destination.position);
            break;

        case CALCULATED:
            screen.message.setMessage("Calculated Destination");
            screen.message.setPosition(&Positions.destination.position);
            break;

        case NOT_SET:
            screen.message.setMessage("No Destination");
            break;
    }

    screen.message.setParent(this->parent);
    screen.message.display();
}

void ClearDestination::display() {
    Positions.clearDestination();
    screen.message.setMessage("Cleared destination");
    screen.message.setParent(this->parent);
    screen.message.display();
}

void DisplayCourse::display() {
    switch (Positions.course.provenance) {
        case PROVIDED:
            screen.message.setMessage("Course");
            screen.message.setScalar(&Positions.course.value);
            break;

        case CALCULATED:
            screen.message.setMessage("Calculated Course");
            screen.message.setScalar(&Positions.course.value);
            break;

        case NOT_SET:
            screen.message.setMessage("No Course");
            break;
    }

    screen.message.setParent(this->parent);
    screen.message.display();
}

void ClearCourse::display() {
    Positions.clearCourse();
    screen.message.setMessage("Cleared course");
    screen.message.setParent(this->parent);
    screen.message.display();
}

void DisplayDistance::display() {
    switch (Positions.distance.provenance) {
        case PROVIDED:
            screen.message.setMessage("Distance");
            screen.message.setScalar(&Positions.distance.value);
            break;

        case CALCULATED:
            screen.message.setMessage("Calculated Distance");
            screen.message.setScalar(&Positions.distance.value);
            break;

        case NOT_SET:
            screen.message.setMessage("No Distance");
            break;
    }

    screen.message.setParent(this->parent);
    screen.message.display();
}

void ClearDistance::display() {
    Positions.clearDistance();
    screen.message.setMessage("Cleared distance");
    screen.message.setParent(this->parent);
    screen.message.display();
}
