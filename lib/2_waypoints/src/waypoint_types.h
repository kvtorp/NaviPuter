//
// The definitions of a waypoint, as the code holds it (info/waypoints.md)
//

#ifndef NAVIPUTER_WAYPOINT_TYPES_H
#define NAVIPUTER_WAYPOINT_TYPES_H
#include <basic_types.h>
#include <records.h>

// Where a waypoint came from: the values of NaviFication (formats/waypoints.toml)
typedef enum waypoint_provenance_t : uint8_t {
    WAYPOINT_TYPED = WAYPOINTS_PROVENANCE_TYPED,
    WAYPOINT_FROM_FIX = WAYPOINTS_PROVENANCE_FROM_FIX,
    WAYPOINT_FROM_ORIGIN = WAYPOINTS_PROVENANCE_FROM_ORIGIN,
    WAYPOINT_MERGED = WAYPOINTS_PROVENANCE_MERGED,
    // Calculated, as a destination from a course and distance, or a fix not converged
    WAYPOINT_CALCULATED = WAYPOINTS_PROVENANCE_CALCULATED,
    // A place of a collection, made by the pipeline (info/lights.md); a copy of one keeps it
    WAYPOINT_COLLECTION = WAYPOINTS_PROVENANCE_COLLECTION
} waypoint_provenance_t;

// What the name does not tell, such as a light's character; empty for the navigator's own
typedef file_text_32 waypoint_description_t;
static_assert(sizeof(waypoint_description_t::buffer) == WAYPOINTS_DESCRIPTION_LENGTH + 1,
              "The description is NaviFication's length");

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

/*
 * The places, ORIGIN, DESTINATION and FIX, are this device's state rather than waypoints of the library: numbered at
 * the top of the range, beyond any file the sequence could fill, shown by name alone, not found by WP<number>, and
 * never merged into another device's file (info/ui-consistency.md, R8). The block below them is kept for places to
 * come
 */
constexpr uint32_t WAYPOINT_PLACES_FIRST = 0xFFFFFF00;
constexpr uint32_t WAYPOINT_DESTINATION_NUMBER = 0xFFFFFFFD;
constexpr uint32_t WAYPOINT_ORIGIN_NUMBER = 0xFFFFFFFE;
constexpr uint32_t WAYPOINT_FIX_NUMBER = 0xFFFFFFFF;

constexpr bool is_place_number(const uint32_t number) {
    return number >= WAYPOINT_PLACES_FIRST;
}

typedef struct waypoint_t {
    uint32_t slot = 0;              // Its place in its file; moved by compaction
    uint32_t number = 0;            // Shown as WP<number>; given once in its file
    file_string name = {};
    waypoint_description_t description = {};
    file_string locationHash = {};  // From the location, given when the waypoint is written (location_hash.h)
    position_coords position = {};
    waypoint_provenance_t provenance = WAYPOINT_TYPED;
    bool deleted = false;
    // Lives only for the routes that hold it (info/routes.md): found by its number, not its name, and deleted when the
    // last route lets go of it
    bool routeOnly = false;
    waypoint_identity_t creator = {};
    uint32_t version = 0;           // Raised at every change; in a merge the higher wins
    write_mark_t changed = {};      // The device and boot of the last change
} waypoint_t;

#endif //NAVIPUTER_WAYPOINT_TYPES_H
