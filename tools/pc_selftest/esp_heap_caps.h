// The PC stand-in for ESP-IDF's heap capabilities, see tools/pc_selftest.py: only logged by the fix calculation
#pragma once

#include <stddef.h>

#define MALLOC_CAP_8BIT 0

inline size_t heap_caps_get_largest_free_block(int) {
    return 4u << 20;
}

inline size_t heap_caps_get_free_size(int) {
    return 4u << 20;
}
