//
// The self test of the device's own files by their storage class, and of flash-only mode
//

#ifndef NAVIPUTER_OWN_FILES_TEST_H
#define NAVIPUTER_OWN_FILES_TEST_H

struct self_test_t;

// In the self test's working files, by storage class: the disposable and low-loss files in one copy, the flash's left
// from a time without the card deleted or offered to the navigator; the result log's copies on the card repaired from
// each other, the results written without the card added to them; a file with no usable header deleted; and the data
// files read in flash-only mode without a look at the card
void test_own_files(self_test_t *test);

#endif //NAVIPUTER_OWN_FILES_TEST_H
