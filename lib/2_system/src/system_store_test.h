//
// The self test of the system store: written, read back, merged, left out when of another device, and written frugally
//

#ifndef NAVIPUTER_SYSTEM_STORE_TEST_H
#define NAVIPUTER_SYSTEM_STORE_TEST_H

struct self_test_t;

// Stores written in the self test's folder, never the navigator's: read back the same, merged by the larger count,
// another device's left out, a damaged line left at zero, and nothing written again when nothing changed
void test_system_store(self_test_t *test);

#endif //NAVIPUTER_SYSTEM_STORE_TEST_H
