#include "waypoint_library.h"
#include <string.h>

WaypointLibrary waypointLibrary = WaypointLibrary();

// The names kept for the places (places.h): a name the navigator gives is never one of them
static const char *const RESERVED_NAMES[] = { "ORIGIN", "DESTINATION", "FIX" };

file_string waypoint_number_key(const uint32_t number) {
    file_string key = {};
    snprintf(key.buffer, sizeof(key.buffer), "WP%lu", (unsigned long) number);
    return key;
}


// ************** The index

const char *WaypointIndexFile::cardPath() const {
    return working_path(WAYPOINT_INDEX);
}

void WaypointIndexFile::initialise() {
    // The card's, or without the card the flash's
    const bool flashNamed = flash_path_of(cardPath(), flashPath, sizeof(flashPath));
    strncpy(path, card_mounted() || !flashNamed ? cardPath() : flashPath, sizeof(path) - 1);
    setFileName(path);

    Index::initialise();

    const uint32_t expected = expectedMatches();
    const bool matches = getState() == RecordState::Synced && getMatchCount() == expected;

    if (matches) {
        return;
    }

    LOG_STATUS("Waypoint index %s holds %lu names, the file %lu: rebuilding", path, (unsigned long) getMatchCount(),
               (unsigned long) expected);

    const unsigned long start = micros();
    const bool builtInMemory = rebuild();
    LOG_STATUS("Waypoint index rebuilt %s in %lu us", builtInMemory ? "in memory" : "in place", micros() - start);

    // Not rebuilt again: two waypoints whose keys read the same would only repeat it
    if (getMatchCount() != expected) {
        LOG_ERROR("ER1511", "Waypoint index rebuilt with %lu names, the file has %lu", (unsigned long) getMatchCount(),
                  (unsigned long) expected);
    }
}

uint32_t WaypointIndexFile::expectedMatches() {
    waypoint_t waypoint;
    uint32_t expected = 0;

    for (uint32_t slot = 0; slot < file.slotCount(); slot++) {
        const bool read = file.get(slot, &waypoint);

        if (!read || waypoint.deleted) {
            continue;
        }

        // As addAll keys it: its name unless it lives only for routes, and its number unless it is a place
        expected += (is_place_number(waypoint.number) ? 0 : 1) +
                    (!waypoint.routeOnly && sanitise(waypoint.name).length > 0 ? 1 : 0);
    }

    return expected;
}

bool WaypointIndexFile::addAll() {
    waypoint_t waypoint;
    bool whole = true;

    for (uint32_t slot = 0; slot < file.slotCount(); slot++) {
        const bool read = file.get(slot, &waypoint);
        whole = whole && read;

        if (!read || waypoint.deleted) {
            continue;
        }

        // A name with nothing the index can hold would make the root a result. One that lives only for routes is
        // found by its number alone
        if (!waypoint.routeOnly && sanitise(waypoint.name).length > 0) {
            add(waypoint.name, slot);
        }

        // A place is found by its name alone
        if (!is_place_number(waypoint.number)) {
            add(waypoint_number_key(waypoint.number), slot);
        }
    }

    return whole;
}

bool WaypointIndexFile::keepFlashCopy() {
    const bool flashNamed = flash_path_of(cardPath(), flashPath, sizeof(flashPath));

    return card_mounted() && flashNamed && Index::keepCopy(cardPath(), flashPath);
}


// ************** The library

void WaypointLibrary::initialise() {
    const bool opened = file.begin();

    if (!opened) {
        LOG_ERROR("ER1512", "Waypoints: the main file could not be opened, its index not built");
        return;
    }

    index.initialise();
    file.end();
    index.keepFlashCopy();
    initialised = true;
}

uint32_t WaypointLibrary::count() {
    const bool opened = file.begin();
    const uint32_t waypoints = opened ? file.count() : 0;
    file.end();

    return waypoints;
}

bool WaypointLibrary::indexMatches() {
    const bool opened = initialised && file.begin();
    const bool matches = opened && index.getMatchCount() == index.expectedMatches();
    file.end();

    return matches;
}

uint32_t WaypointLibrary::slotCount() {
    const bool opened = file.begin();
    const uint32_t slots = opened ? file.slotCount() : 0;
    file.end();

    return slots;
}

bool WaypointLibrary::get(const uint32_t slot, waypoint_t *waypoint) {
    const bool found = file.begin() && file.get(slot, waypoint);
    file.end();

    return found;
}

// Whether a name is one kept for the places, as the index sees it
static bool reserved(Index &index, const file_string &name) {
    const lookup_seq key = index.sanitise(name);
    bool found = false;

    for (const char *place : RESERVED_NAMES) {
        file_string placeName = {};
        strncpy(placeName.buffer, place, FILE_STRING_LENGTH);
        const lookup_seq placeKey = index.sanitise(placeName);

        found = found || (placeKey.length == key.length && memcmp(placeKey.buffer, key.buffer, key.length) == 0);
    }

    return found;
}

bool WaypointLibrary::uniqueName(file_string *name) {
    const file_string asGiven = *name;

    if (index.sanitise(asGiven).length == 0) {
        return false;
    }

    for (int suffix = 2; suffix < 1000 && (index.exists(*name) || reserved(index, *name)); suffix++) {
        char ending[8];
        const int endingLength = snprintf(ending, sizeof(ending), "-%d", suffix);
        const size_t kept = strnlen(asGiven.buffer, FILE_STRING_LENGTH);
        const size_t room = FILE_STRING_LENGTH - (size_t) endingLength;

        *name = {};
        memcpy(name->buffer, asGiven.buffer, kept < room ? kept : room);
        strcat(name->buffer, ending);
    }

    return true;
}

// A waypoint's name and number into the index, or out of it; the flash's copy kept with the card's
bool WaypointLibrary::indexWaypoint(const waypoint_t &waypoint, const bool add) {
    if (!initialised) {
        LOG_ERROR("ER1515", "Waypoints: the index is not initialised");
        return false;
    }

    index.openFile(true);

    if (index.getState() != RecordState::Synced) {
        LOG_ERROR("ER1513", "Waypoints: the index could not be opened for writing");
        return false;
    }

    // One that lives only for routes is found by its number alone
    const bool named = !waypoint.routeOnly && index.sanitise(waypoint.name).length > 0;

    if (add && named) {
        index.add(waypoint.name, waypoint.slot);
    }

    if (!add && named) {
        index.remove(waypoint.name);
    }

    // A place is found by its name alone
    if (add && !is_place_number(waypoint.number)) {
        index.add(waypoint_number_key(waypoint.number), waypoint.slot);
    }

    if (!add && !is_place_number(waypoint.number)) {
        index.remove(waypoint_number_key(waypoint.number));
    }

    index.closeFile();
    index.keepFlashCopy();
    return true;
}

bool WaypointLibrary::add(waypoint_t *waypoint) {
    const bool named = initialised && uniqueName(&waypoint->name);

    if (!named) {
        LOG_ERROR("ER1514", "Waypoints: a name with no letter or digit cannot be found, not added");
        return false;
    }

    return addAsIs(waypoint);
}

bool WaypointLibrary::addAsIs(waypoint_t *waypoint, const uint32_t placeNumber) {
    const bool added = initialised && file.begin() && file.add(waypoint, placeNumber);
    file.end();

    return added && indexWaypoint(*waypoint, true);
}

bool WaypointLibrary::findName(const file_string &name, waypoint_t *found) {
    const lookup_seq key = index.sanitise(name);
    const index_result_t results = initialised && key.length > 0 ? index.lookup(key) : index_result_t();

    // The lookup gives the names that begin with it too: the one whose name reads the same
    for (int n = 0; n < results.count; n++) {
        const bool read = get(results.results[n], found);
        const lookup_seq foundKey = read ? index.sanitise(found->name) : lookup_seq();
        const bool same = read && !found->deleted && !found->routeOnly && foundKey.length == key.length &&
                          memcmp(foundKey.buffer, key.buffer, key.length) == 0;

        if (same) {
            return true;
        }
    }

    return false;
}

bool WaypointLibrary::findNumber(const uint32_t number, waypoint_t *found) {
    const file_string key = waypoint_number_key(number);
    const lookup_seq typed = index.sanitise(key);
    const index_result_t results = initialised ? index.lookup(typed) : index_result_t();

    // WP1 begins WP12 too: the one of this number
    for (int n = 0; n < results.count; n++) {
        const bool read = get(results.results[n], found);

        if (read && !found->deleted && found->number == number) {
            return true;
        }
    }

    return false;
}

bool WaypointLibrary::addRouteOnly(waypoint_t *waypoint) {
    waypoint->routeOnly = true;
    return addAsIs(waypoint);
}

bool WaypointLibrary::makeRouteOnly(const uint32_t slot) {
    waypoint_t held;
    const bool found = initialised && get(slot, &held);

    if (!found || held.deleted) {
        return false;
    }

    if (held.routeOnly) {
        return true;
    }

    // Out of the index under its name and number, back under its number alone
    indexWaypoint(held, false);
    held.routeOnly = true;
    const bool changed = file.begin() && file.change(&held);
    file.end();

    if (!changed) {
        held.routeOnly = false;
    }

    return indexWaypoint(held, true) && changed;
}

bool WaypointLibrary::setReserved(const char *name, const position_coords &position,
                                  const waypoint_provenance_t provenance, const waypoint_description_t &description) {
    waypoint_t waypoint;
    strncpy(waypoint.name.buffer, name, FILE_STRING_LENGTH);
    const bool present = findName(waypoint.name, &waypoint);

    // What it is set from replaces what it held, the description too: a register (info/lights.md)
    waypoint.position = position;
    waypoint.provenance = provenance;
    waypoint.description = description;

    // A place has its number; one from before the numbers, or a dated fix, the sequence's
    const uint32_t placeNumber = strcmp(name, "ORIGIN") == 0 ? WAYPOINT_ORIGIN_NUMBER :
                                 strcmp(name, "DESTINATION") == 0 ? WAYPOINT_DESTINATION_NUMBER :
                                 strcmp(name, "FIX") == 0 ? WAYPOINT_FIX_NUMBER : 0;
    const bool renumbered = present && placeNumber != 0 && waypoint.number != placeNumber;

    // A place kept under a number of the sequence, from before: made again under its own
    if (renumbered) {
        LOG_STATUS("Waypoints: %s, WP%lu, renumbered as a place", name, (unsigned long) waypoint.number);
        const bool removed = remove(waypoint.slot);
        return removed && addAsIs(&waypoint, placeNumber);
    }

    // Its position changes, not its name: the index stays as it is
    if (present) {
        const bool changed = file.begin() && file.change(&waypoint);
        file.end();
        return changed;
    }

    return addAsIs(&waypoint, placeNumber);
}

bool WaypointLibrary::removeReserved(const char *name) {
    waypoint_t waypoint;
    file_string placeName = {};
    strncpy(placeName.buffer, name, FILE_STRING_LENGTH);

    const bool present = findName(placeName, &waypoint);

    return !present || remove(waypoint.slot);
}

bool WaypointLibrary::change(waypoint_t *waypoint) {
    waypoint_t held;
    const bool found = initialised && get(waypoint->slot, &held);

    if (!found || held.deleted) {
        return false;
    }

    // Out of the index under its old name first, so that the new may be the old again
    indexWaypoint(held, false);

    const bool named = uniqueName(&waypoint->name);
    const bool changed = named && file.begin() && file.change(waypoint);
    file.end();

    // Back in the index, under its new name or, if it could not be changed, its old
    return indexWaypoint(changed ? *waypoint : held, true) && changed;
}

bool WaypointLibrary::remove(const uint32_t slot) {
    waypoint_t held;
    const bool found = initialised && get(slot, &held);

    if (!found || held.deleted) {
        return found;
    }

    const bool removed = file.begin() && file.remove(slot);
    file.end();

    return removed && indexWaypoint(held, false);
}

bool WaypointLibrary::compact(uint32_t *moved) {
    const bool compacted = initialised && file.begin() && file.compact(moved);

    // The slots have changed: the index built again, from the file as it is now
    const bool opened = initialised && file.begin();

    if (opened) {
        index.rebuild();
    }

    file.end();
    index.keepFlashCopy();

    return compacted && opened;
}

index_result_t WaypointLibrary::lookup(const lookup_seq &typed) {
    return initialised ? index.lookup(typed) : index_result_t();
}

void WaypointLibrary::autocomplete(file_string *typed) {
    if (initialised) {
        index.autocomplete(typed);
    }
}
