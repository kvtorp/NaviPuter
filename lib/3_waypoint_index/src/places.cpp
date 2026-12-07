#include "places.h"
#include "waypoint_library.h"
#include <string.h>

Places places = Places(waypointLibrary);

position_p Places::place(const char *name) {
    position_p found;
    waypoint_t waypoint;
    file_string placeName = {};
    strncpy(placeName.buffer, name, FILE_STRING_LENGTH);

    const bool present = library.findName(placeName, &waypoint);

    if (!present) {
        return found;
    }

    found.position = waypoint.position;
    found.provenance = waypoint.provenance == WAYPOINT_CALCULATED ? CALCULATED : PROVIDED;
    return found;
}

bool Places::setPlace(const char *name, const position_coords &position, const provenance_option provenance,
                      const waypoint_provenance_t source) {
    const waypoint_provenance_t kept = provenance == CALCULATED ? WAYPOINT_CALCULATED : source;
    const bool set = library.setReserved(name, position, kept);

    if (!set) {
        LOG_ERROR("ER1516", "Places: %s could not be set", name);
    }

    return set;
}

position_p Places::origin() {
    return place(ORIGIN_WAYPOINT);
}

position_p Places::destination() {
    return place(DESTINATION_WAYPOINT);
}

bool Places::setOrigin(const position_coords &position, const provenance_option provenance,
                       const waypoint_provenance_t source) {
    return setPlace(ORIGIN_WAYPOINT, position, provenance, source);
}

bool Places::setDestination(const position_coords &position, const provenance_option provenance,
                            const waypoint_provenance_t source) {
    return setPlace(DESTINATION_WAYPOINT, position, provenance, source);
}

bool Places::clearOrigin() {
    return library.removeReserved(ORIGIN_WAYPOINT);
}

bool Places::clearDestination() {
    return library.removeReserved(DESTINATION_WAYPOINT);
}

bool Places::recordFix(const position_coords &position, const bool converged, const timepoint_t &time) {
    const provenance_option provenance = converged ? PROVIDED : CALCULATED;
    const bool fixSet = setPlace(FIX_WAYPOINT, position, provenance, WAYPOINT_FROM_FIX);
    const bool originSet = setPlace(ORIGIN_WAYPOINT, position, provenance, WAYPOINT_FROM_FIX);

    // For reference, as the log book would have it: one for every fix, its name its time
    if (time.year == 0) {
        return fixSet && originSet;
    }

    waypoint_t dated;
    snprintf(dated.name.buffer, sizeof(dated.name.buffer), "FIX%04lu%02lu%02lu%02lu%02lu", (unsigned long) time.year,
             (unsigned long) time.month, (unsigned long) time.day, (unsigned long) time.hour,
             (unsigned long) time.minute);
    dated.position = position;
    dated.provenance = converged ? WAYPOINT_FROM_FIX : WAYPOINT_CALCULATED;

    const bool datedAdded = library.add(&dated);
    return fixSet && originSet && datedAdded;
}
