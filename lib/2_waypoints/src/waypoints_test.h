//
// The self test of the waypoint files
//

#ifndef NAVIPUTER_WAYPOINTS_TEST_H
#define NAVIPUTER_WAYPOINTS_TEST_H

struct self_test_t;

// In the self test's main waypoint file: adding, reading back, changing, deleting and reusing a slot, adopting one of
// another device, compaction, and the copies on both media the same
void test_waypoints(self_test_t *test);

// The location hash against the values of NaviFication's model (location_hash.h)
void test_location_hash(self_test_t *test);

// Nearby, by the location hash, on places of its own (nearby.h)
void test_nearby(self_test_t *test);

#endif //NAVIPUTER_WAYPOINTS_TEST_H
