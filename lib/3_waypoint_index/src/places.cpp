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
                      const waypoint_provenance_t source, const waypoint_description_t &description) {
    const waypoint_provenance_t kept = provenance == CALCULATED ? WAYPOINT_CALCULATED : source;
    const bool set = library.setReserved(name, position, kept, description);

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

position_p Places::fix() {
    return place(FIX_WAYPOINT);
}

bool Places::setOrigin(const position_coords &position, const provenance_option provenance,
                       const waypoint_provenance_t source, const waypoint_description_t &description) {
    return setPlace(ORIGIN_WAYPOINT, position, provenance, source, description);
}

bool Places::setDestination(const position_coords &position, const provenance_option provenance,
                            const waypoint_provenance_t source, const waypoint_description_t &description) {
    return setPlace(DESTINATION_WAYPOINT, position, provenance, source, description);
}

waypoint_description_t Places::description(const bool origin) {
    waypoint_t waypoint;
    file_string placeName = {};
    strncpy(placeName.buffer, origin ? ORIGIN_WAYPOINT : DESTINATION_WAYPOINT, FILE_STRING_LENGTH);

    const bool present = library.findName(placeName, &waypoint);
    return present ? waypoint.description : waypoint_description_t();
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

    // For reference, as the log book would have it: one for every fix, its name its time. The same sights calculated
    // again give the same time: that waypoint is changed, not another added
    if (time.year == 0) {
        return fixSet;
    }

    char dated[FILE_STRING_LENGTH + 1] = {};
    snprintf(dated, sizeof(dated), "FIX%04lu%02lu%02lu%02lu%02lu", (unsigned long) time.year,
             (unsigned long) time.month, (unsigned long) time.day, (unsigned long) time.hour,
             (unsigned long) time.minute);

    const bool datedSet = setPlace(dated, position, provenance, WAYPOINT_FROM_FIX);
    return fixSet && datedSet;
}
