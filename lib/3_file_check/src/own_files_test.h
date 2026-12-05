//
// The self test of the device's own files on both media, and of flash-only mode
//

#ifndef NAVIPUTER_OWN_FILES_TEST_H
#define NAVIPUTER_OWN_FILES_TEST_H

struct self_test_t;

// In the self test's working files: every write on both media, a damaged record read from the flash's copy, the file
// check and repair of a damaged copy, the newer copy over the older when the card mounts, another device's copy kept
// apart, and the data files read in flash-only mode without a look at the card
void test_own_files(self_test_t *test);

#endif //NAVIPUTER_OWN_FILES_TEST_H
