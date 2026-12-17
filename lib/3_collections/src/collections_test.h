//
// The self test of the collections: the lights on the card, read and found by name and number
//

#ifndef NAVIPUTER_COLLECTIONS_TEST_H
#define NAVIPUTER_COLLECTIONS_TEST_H

struct self_test_t;

/*
 * The lights, where the card holds them: places read, each found by its name and by WP<number> at its slot, the index
 * holding a name and a number for each, and the location hashes the pipeline gave them the device's own for their
 * locations. Without them, says so and passes: they are not needed for a fix
 */
void test_collections(self_test_t *test);

#endif //NAVIPUTER_COLLECTIONS_TEST_H
