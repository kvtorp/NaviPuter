//
// Serial dumps of the astronomy's working, step by step, to check it by hand or against an outside almanac
//

#ifndef NAVIPUTER_ASTRO_LOGGING_H
#define NAVIPUTER_ASTRO_LOGGING_H

#include <stars_types.h>

// The almanac of a body: the time, the earth's attitude and position, and the body's direction through the steps
void serial_dump_almanac(const almanac_t &almanac);

// A sight reduction: what was entered, each correction, and the body's ground position. The almanac of the sight has
// a dump of its own
void serial_dump_observation(const observation_t &observation);

// Where a body is seen from a place on earth, from the geometric altitude to the sextant reading
void serial_dump_horizon(const horizon_position_t &position);

#endif //NAVIPUTER_ASTRO_LOGGING_H
