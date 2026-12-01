//
// The navigation calculations on the values of the persistence record: course and distance, destination, course
// offset, and the odometer. Each takes its values from the record, stores what it calculates there, saves the
// record, and returns what it did, for the screens to show
//

#ifndef NAVIPUTER_NAVIGATION_H
#define NAVIPUTER_NAVIGATION_H

#include <basic_types.h>


// Course and distance from the origin to the destination along the rhumb line. With a speed, also the time it takes;
// with a time, the speed it takes
typedef struct course_distance_t {
    bool originMissing = false;
    bool destinationMissing = false;
    bool calculated = false;        // Neither is missing: the values below are set and stored
    double course = 0;              // Degrees
    double distance = 0;            // nm
    bool durationCalculated = false;
    double duration = 0;            // Hours, from the speed
    bool speedCalculated = false;
    double speed = 0;               // Knots, from the duration
    bool saved = false;
} course_distance_t;

course_distance_t calculate_course_distance();


// The destination reached from the origin along the course, over the distance, or over speed times duration if no
// distance is set
typedef struct destination_t {
    bool originMissing = false;
    bool courseMissing = false;
    bool distanceMissing = false;   // No distance, and no speed and duration to make one
    bool poleReached = false;       // The rhumb line winds into a pole before the distance is run: no destination
    bool calculated = false;        // Nothing missing, and a destination: the values below are set and stored
    position_coords destination = {};
    bool saved = false;
} destination_t;

destination_t calculate_destination();


// The distance and side to pass the destination by, for the course offset. Asked for each time, never stored
typedef struct course_offset_t {
    scalar_p distance;  // nm
    int_p direction;    // 1 passes by starboard, -1 by port
} course_offset_t;

/*
 * The course that passes the destination at the offset distance, on the given side: the course and distance to the
 * destination are calculated first, then the course is turned by the offset. The destination is cleared, the new
 * course is the one to steer. Already within the offset distance, no course passes at that distance: the course is
 * cleared instead, rather than left to steer straight at the destination.
 */
typedef struct course_offset_result_t {
    course_distance_t toDestination;
    bool within = false;            // Already within the offset distance: no course
    double offset = 0;              // Degrees, the turn from the course to the destination
    double course = 0;              // Degrees, the new course
    bool saved = false;
} course_offset_result_t;

course_offset_result_t calculate_course_offset(const course_offset_t &offset);


// The leg from the origin to the destination is travelled: its distance along the rhumb line, onto the odometer. The
// destination becomes the origin, and is cleared
typedef struct travel_t {
    bool originMissing = false;
    bool destinationMissing = false;
    bool travelled = false;         // Neither is missing: the values below are set and stored
    double leg = 0;                 // nm
    double odometer = 0;            // nm, with the leg
    bool saved = false;
} travel_t;

travel_t travel_to_destination();

#endif //NAVIPUTER_NAVIGATION_H
