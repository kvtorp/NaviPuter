#include "navigation.h"
#include <angles.h>
#include <geodesy.h>
#include <persistence.h>
#include <vector.h>


course_distance_t calculate_course_distance() {
    course_distance_t result;
    const position_p origin = Persistence.getOrigin();
    const position_p destination = Persistence.getDestination();
    result.originMissing = origin.provenance == NOT_SET;
    result.destinationMissing = destination.provenance == NOT_SET;

    if (result.originMissing || result.destinationMissing) {
        return result;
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

    loxodrome_course_distance(origin.position, destination.position, &result.course, &result.distance);
    result.calculated = true;

    Persistence.setDistance(result.distance, CALCULATED);
    Persistence.setCourse(result.course, CALCULATED);

    if (hasSpeed) {
        result.duration = result.distance / speed.value;
        result.durationCalculated = true;
        Persistence.setDuration(result.duration, CALCULATED);
    }

    if (hasDuration) {
        result.speed = result.distance / duration.value;
        result.speedCalculated = true;
        Persistence.setSpeed(result.speed, CALCULATED);
    }

    result.saved = save_persistence();
    return result;
}


destination_t calculate_destination() {
    destination_t result;
    const position_p origin = Persistence.getOrigin();
    const scalar_p course = Persistence.getCourse();
    const scalar_p speed = Persistence.getSpeed();
    const scalar_p duration = Persistence.getDuration();
    const scalar_p distance = Persistence.getDistance();

    const bool distanceSet = distance.provenance != NOT_SET && distance.value != 0;
    const bool speedSet = speed.provenance != NOT_SET && speed.value != 0;
    const bool durationSet = duration.provenance != NOT_SET && duration.value != 0;

    result.originMissing = origin.provenance == NOT_SET;
    result.courseMissing = course.provenance == NOT_SET;
    result.distanceMissing = !distanceSet && !(speedSet && durationSet);

    if (result.originMissing || result.courseMissing || result.distanceMissing) {
        return result;
    }

    const double travelled = distanceSet ? distance.value : speed.value * duration.value;

    if (!distanceSet) {
        Persistence.setDistance(travelled, CALCULATED);
    }

    result.destination = loxodrome_destination(origin.position, course.value, travelled);
    result.calculated = true;
    Persistence.setDestinationLatLon(result.destination.latitude, result.destination.longitude, CALCULATED);

    result.saved = save_persistence();
    return result;
}


course_offset_result_t calculate_course_offset(const course_offset_t &offset) {
    course_offset_result_t result;
    result.toDestination = calculate_course_distance();

    if (!result.toDestination.calculated) {
        return result;
    }

    const double distance = result.toDestination.distance;

    // Already inside the circle to stay out of: no course passes at that distance. The course just calculated heads
    // straight for the destination, so it is cleared rather than left to steer
    if (offset.distance.value >= distance) {
        result.within = true;
        Persistence.clearCourse();
        result.saved = save_persistence();
        return result;
    }

    result.offset = rad2deg(asin(offset.distance.value / distance));
    result.course = normalise_course(result.toDestination.course + offset.direction.value * result.offset);
    Persistence.setCourse(result.course, CALCULATED);

    // The course is the one to steer now; the destination it was made for is passed by
    Persistence.clearDestination();

    result.saved = save_persistence();
    return result;
}


travel_t travel_to_destination() {
    travel_t result;
    const position_p origin = Persistence.getOrigin();
    const position_p destination = Persistence.getDestination();
    result.originMissing = origin.provenance == NOT_SET;
    result.destinationMissing = destination.provenance == NOT_SET;

    if (result.originMissing || result.destinationMissing) {
        return result;
    }

    // Straight through: the chord between the two locations on the unit sphere, in nm. Shorter than the great circle
    // by a part in 24 of the square of the angle, 3 m in 100 nm
    const Vector3D chord = unit(destination.position.location) - unit(origin.position.location);
    result.leg = norm(chord) * NM_PER_RADIAN;
    result.odometer = Persistence.getOdometer() + result.leg;
    result.travelled = true;

    Persistence.setOdometer(result.odometer);
    Persistence.setOrigin(destination);
    Persistence.clearDestination();

    result.saved = save_persistence();
    return result;
}
