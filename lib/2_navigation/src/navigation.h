//
// The navigation calculations: course and distance, destination, course offset, and the odometer. The origin and
// destination are given, as the screens have them from the waypoints (places.h); the other values are taken from the
// persistence record, and what is calculated of them is stored there and the record saved. Each returns what it did,
// for the screens to show, and to store a new origin or destination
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

course_distance_t calculate_course_distance(const position_p &origin, const position_p &destination);


// The destination reached from the origin along the course, over the distance, or over speed times duration if no
// distance is set
typedef struct destination_t {
    bool originMissing = false;
    bool courseMissing = false;
    bool distanceMissing = false;   // No distance, and no speed and duration to make one
    bool poleReached = false;       // The rhumb line winds into a pole before the distance is run: no destination
    bool calculated = false;        // Nothing missing, and a destination: the values below are set
    position_coords destination = {};   // For the caller to keep as the destination, calculated
    bool saved = false;
} destination_t;

destination_t calculate_destination(const position_p &origin);


// The distance and side to pass the destination by, for the course offset. Asked for each time, never stored
typedef struct course_offset_t {
    scalar_p distance;  // nm
    int_p direction;    // 1 passes by starboard, -1 by port
} course_offset_t;

/*
 * The course that passes the destination at the offset distance, on the given side: the course and distance to the
 * destination are calculated first, then the course is turned by the offset. The destination is passed by: the
 * caller clears it, the new course is the one to steer. Already within the offset distance, no course passes at that
 * distance: the course is cleared instead, rather than left to steer straight at the destination.
 */
typedef struct course_offset_result_t {
    course_distance_t toDestination;
    bool within = false;            // Already within the offset distance: no course
    double offset = 0;              // Degrees, the turn from the course to the destination
    double course = 0;              // Degrees, the new course
    bool destinationPassed = false; // A new course: the destination is to be cleared by the caller
    bool saved = false;
} course_offset_result_t;

course_offset_result_t calculate_course_offset(const course_offset_t &offset, const position_p &origin,
                                               const position_p &destination);


// The leg from the origin to the destination is travelled: its distance along the rhumb line, onto the odometer. The
// caller makes the destination the origin, and clears it
typedef struct travel_t {
    bool originMissing = false;
    bool destinationMissing = false;
    bool travelled = false;         // Neither is missing: the values below are set and stored
    double leg = 0;                 // nm
    double odometer = 0;            // nm, with the leg
    bool saved = false;
} travel_t;

travel_t travel_to_destination(const position_p &origin, const position_p &destination);

#endif //NAVIPUTER_NAVIGATION_H
