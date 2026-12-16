//
// The self test of the routes
//

#ifndef NAVIPUTER_ROUTE_BOOK_TEST_H
#define NAVIPUTER_ROUTE_BOOK_TEST_H

struct self_test_t;

// In the self test's files: routes made, points inserted and removed, the lists walked both ways; a waypoint a route
// holds kept for it when deleted, and gone with the last route; the origin copied in; a route followed leg by leg
void test_routes(self_test_t *test);

#endif //NAVIPUTER_ROUTE_BOOK_TEST_H
