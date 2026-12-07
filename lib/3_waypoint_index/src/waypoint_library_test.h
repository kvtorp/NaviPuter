//
// The self test of the waypoint library: the waypoint file and its index together
//

#ifndef NAVIPUTER_WAYPOINT_LIBRARY_TEST_H
#define NAVIPUTER_WAYPOINT_LIBRARY_TEST_H

struct self_test_t;

// In the self test's files: waypoints found by name and by number as they are added, a name in use made unique,
// a deleted one no longer found, a changed name found under the new, compaction, and an index that does not match the
// file rebuilt
void test_waypoint_library(self_test_t *test);

#endif //NAVIPUTER_WAYPOINT_LIBRARY_TEST_H
