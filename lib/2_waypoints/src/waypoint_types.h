//
// The definitions of a waypoint, as the code holds it (info/waypoints.md)
//

#ifndef NAVIPUTER_WAYPOINT_TYPES_H
#define NAVIPUTER_WAYPOINT_TYPES_H
#include <basic_types.h>
#include <records.h>

// Where a waypoint came from
typedef enum waypoint_provenance_t : uint8_t {
    WAYPOINT_TYPED = 0,
    WAYPOINT_FROM_FIX = 1,
    WAYPOINT_FROM_ORIGIN = 2,
    WAYPOINT_MERGED = 3,
    WAYPOINT_CALCULATED = 4         // Calculated, as a destination from a course and distance, or a fix not converged
} waypoint_provenance_t;

// What makes it the same waypoint on every device: the device that made it, its boot then, and the count of waypoints
// made in that boot
// Plain data, without defaults, so that it is given with braces; a waypoint_t zeroes its own
typedef struct waypoint_identity_t {
    uint64_t device;
    uint32_t boot;
    uint16_t sequence;
} waypoint_identity_t;

constexpr bool same_identity(const waypoint_identity_t &a, const waypoint_identity_t &b) {
    return a.device == b.device && a.boot == b.boot && a.sequence == b.sequence;
}

typedef struct waypoint_t {
    uint32_t slot = 0;              // Its place in its file; moved by compaction
    uint32_t number = 0;            // Shown as WP<number>; given once in its file
    file_string name = {};
    file_string locationHash = {};  // Empty until designed
    position_coords position = {};
    waypoint_provenance_t provenance = WAYPOINT_TYPED;
    bool deleted = false;
    waypoint_identity_t creator = {};
    uint32_t version = 0;           // Raised at every change; in a merge the higher wins
    write_mark_t changed = {};      // The device and boot of the last change
} waypoint_t;

#endif //NAVIPUTER_WAYPOINT_TYPES_H
