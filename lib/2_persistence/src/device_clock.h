//
// The device clock, part of the persistent state of the device: the time the navigator set. Its screens are in
// device_ui.h
//

#ifndef NAVIPUTER_DEVICE_CLOCK_H
#define NAVIPUTER_DEVICE_CLOCK_H

#include <basic_types.h>

// The device clock: the time the navigator set, kept in the record. Not a running clock
void load_now();
void set_now(timepoint_t n);
timepoint_t get_now();

#endif //NAVIPUTER_DEVICE_CLOCK_H
