#include "positions.h"
#include <persistence.h>

#include "../../persistence/src/persistence.h"


PositionalData::PositionalData() {
    origin.provenance = NOT_SET;
    destination.provenance = NOT_SET;
    course.provenance = NOT_SET;
    distance.provenance = NOT_SET;
    speed.provenance = NOT_SET;
    duration.provenance = NOT_SET;
    odometer = 0;
}


void PositionalData::load() {
    if (Persistence.getState() != RecordState::Synced) {
        return;
    }

    origin.position.latitude = Persistence.getOriginLatitude();
    origin.position.longitude = Persistence.getOriginLongitude();
    origin.provenance = Persistence.getOriginProvenance();
    destination.position.latitude = Persistence.getDestinationLatitude();
    destination.position.longitude = Persistence.getDestinationLongitude();
    destination.provenance = Persistence.getDestinationProvenance();
    distance.value = Persistence.getDistance();
    distance.provenance = Persistence.getDistanceProvenance();
    duration.value = Persistence.getDuration();
    duration.provenance = Persistence.getDurationProvenance();
    course.value = Persistence.getCourse();
    course.provenance = Persistence.getCourseProvenance();
    speed.value = Persistence.getSpeed();
    speed.provenance = Persistence.getSpeedProvenance();
    odometer = Persistence.getOdometer();
}



void PositionalData::save() {
    if (Persistence.getState() != RecordState::Synced) {
        return;
    }

    Persistence.setOriginLatitude(origin.position.latitude);
    Persistence.setOriginLongitude(origin.position.longitude);
    Persistence.setOriginProvenance(origin.provenance);
    Persistence.setDestinationLatitude(destination.position.latitude);
    Persistence.setDestinationLongitude(destination.position.longitude);
    Persistence.setDestinationProvenance(destination.provenance);
    Persistence.setDistance(distance.value);
    Persistence.setDistanceProvenance(distance.provenance);
    Persistence.setDuration(duration.value);
    Persistence.setDurationProvenance(duration.provenance);
    Persistence.setCourse(course.value);
    Persistence.setCourseProvenance(course.provenance);
    Persistence.setSpeed(speed.value);
    Persistence.setSpeedProvenance(speed.provenance);
    Persistence.setOdometer(odometer);

    Persistence.saveRecord();
}


void PositionalData::setOrigin(const position_coords p) {
    origin.position = p;
    origin.provenance = PROVIDED;
    save();
}

void PositionalData::setCalculatedOrigin(const position_coords p) {
    origin.position = p;
    origin.provenance = CALCULATED;
    save();
}

void PositionalData::clearOrigin() {
    clearPosition(&origin);
    save();
}


void PositionalData::setDestination(const position_coords p) {
    destination.position = p;
    destination.provenance = PROVIDED;
    save();
}

void PositionalData::setCalculatedDestination(const position_coords p) {
    destination.position = p;
    destination.provenance = CALCULATED;
    save();
}

void PositionalData::clearDestination() {
    clearPosition(&destination);
    save();
}

void PositionalData::setCourse(const double c) {
    course.value = c;
    course.provenance = PROVIDED;
    normaliseCourse();
    save();
}

void PositionalData::setCalculatedCourse(const double c) {
    course.value = c;
    course.provenance = CALCULATED;
    normaliseCourse();
    save();
}

void PositionalData::normaliseCourse() {
    while (course.value >= 360) {
        course.value -= 360;
    }

    while (course.value < 0) {
        course.value += 360;
    }
}

void PositionalData::clearCourse() {
    clearScalar(&course);
    save();
}

void PositionalData::setDistance(const double d) {
    distance.value = d;
    distance.provenance = PROVIDED;
    save();
}

void PositionalData::setCalculatedDistance(const double d) {
    distance.value = d;
    distance.provenance = CALCULATED;
    save();
}

void PositionalData::clearDistance() {
    clearScalar(&distance);
    save();
}


void PositionalData::setSpeed(const double s) {
    speed.value = s;
    speed.provenance = PROVIDED;
    save();
}

void PositionalData::setCalculatedSpeed(const double s) {
    save();
    speed.value = s;
    speed.provenance = CALCULATED;
}

void PositionalData::clearSpeed() {
    clearScalar(&speed);
    save();
}


void PositionalData::setDuration(const double d) {
    duration.value = d;
    duration.provenance = PROVIDED;
    save();
}

void PositionalData::setCalculatedDuration(const double d) {
    duration.value = d;
    duration.provenance = CALCULATED;
    save();
}

void PositionalData::clearDuration() {
    clearScalar(&duration);
    save();
}


void PositionalData::setOffsetDistance(const double od) {
    offsetDistance.value = od;
    offsetDistance.provenance = PROVIDED;
}

void PositionalData::clearOffsetDistance() {
    clearScalar(&offsetDistance);
}

void PositionalData::setOffsetDirection(const int od) {
    offsetDirection.value = od;
    offsetDirection.provenance = PROVIDED;
}

void PositionalData::clearOffsetDirection() {
    offsetDirection.value = 0;
    offsetDirection.provenance = NOT_SET;
}


void PositionalData::clearCalculated() {
    clearCalculatedPosition(&origin);
    clearCalculatedPosition(&destination);
    clearCalculatedScalar(&course);
    clearCalculatedScalar(&distance);
    clearCalculatedScalar(&speed);
    clearCalculatedScalar(&duration);
}

void PositionalData::resetOdometer() {
    odometer = 0;
}

void PositionalData::clearPosition(position_p *p) {
    p->position.longitude = 0;
    p->position.latitude = 0;
    p->provenance = NOT_SET;
}

void PositionalData::clearScalar(scalar_p *v) {
    v->value = 0;
    v->provenance = NOT_SET;
}

void PositionalData::clearCalculatedPosition(position_p *p) {
    if (p->provenance == CALCULATED) {
        p->position.longitude = 0;
        p->position.latitude = 0;
        p->provenance = NOT_SET;
    }
}

void PositionalData::clearCalculatedScalar(scalar_p *v) {
    if (v->provenance == CALCULATED) {
        v->value = 0;
        v->provenance = NOT_SET;
    }
}


PositionalData Positions;


//
