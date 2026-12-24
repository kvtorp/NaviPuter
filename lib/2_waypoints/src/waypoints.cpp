#include "waypoints.h"
#include "location_hash.h"
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

WaypointFile mainWaypoints = WaypointFile(MAIN_WAYPOINTS);

// Waypoints made in this boot, for the creator's sequence: with the device and the boot, never repeated
static uint16_t madeThisBoot = 0;


// ************** Records

void waypoint_into_record(const waypoint_t &waypoint, WaypointRecord &record) {
    record.placeAt(waypoint.slot);
    record.setNumber(waypoint.number);
    record.setName(waypoint.name);
    record.setDescription(waypoint.description);
    // From the location, whatever the waypoint holds: a position changed changes its hash
    record.setLocationHash(location_hash(waypoint.position.location));
    record.setLatitude(waypoint.position.latitude);
    record.setLongitude(waypoint.position.longitude);
    record.setLocation(0, waypoint.position.location.x);
    record.setLocation(1, waypoint.position.location.y);
    record.setLocation(2, waypoint.position.location.z);
    record.setProvenance(waypoint.provenance);
    record.setDeleted(waypoint.deleted ? 1 : 0);
    record.setRouteOnly(waypoint.routeOnly ? 1 : 0);
    record.setCreatorDeviceHigh((uint16_t) (waypoint.creator.device >> 32));
    record.setCreatorDeviceLow((uint32_t) waypoint.creator.device);
    record.setCreatorBoot(waypoint.creator.boot);
    record.setCreatorSequence(waypoint.creator.sequence);
    record.setVersion(waypoint.version);
    record.setChangedDeviceHigh((uint16_t) (waypoint.changed.device >> 32));
    record.setChangedDeviceLow((uint32_t) waypoint.changed.device);
    record.setChangedBoot(waypoint.changed.boot);
}

void waypoint_from_record(const WaypointRecord &record, waypoint_t *waypoint) {
    waypoint->slot = record.getSlot();
    waypoint->number = record.getNumber();
    waypoint->name = record.getName();
    waypoint->description = record.getDescription();
    waypoint->locationHash = record.getLocationHash();
    waypoint->position.latitude = record.getLatitude();
    waypoint->position.longitude = record.getLongitude();
    waypoint->position.location = { record.getLocation(0), record.getLocation(1), record.getLocation(2) };
    waypoint->provenance = (waypoint_provenance_t) record.getProvenance();
    waypoint->deleted = record.getDeleted() != 0;
    waypoint->routeOnly = record.getRouteOnly() != 0;
    waypoint->creator.device = ((uint64_t) record.getCreatorDeviceHigh() << 32) | record.getCreatorDeviceLow();
    waypoint->creator.boot = record.getCreatorBoot();
    waypoint->creator.sequence = record.getCreatorSequence();
    waypoint->version = record.getVersion();
    waypoint->changed.device = ((uint64_t) record.getChangedDeviceHigh() << 32) | record.getChangedDeviceLow();
    waypoint->changed.boot = record.getChangedBoot();
}


// ************** The file

bool WaypointFile::begin() {
    end();

    // The device's own on both media; another, the one file. O_CREAT alone fails on the card: opened, or made
    const bool present = !own && file_exists(path());
    file = own ? open_own_file(path(), FILE_TYPE_WAYPOINTS, true) : own_file_t();
    file.primary = own ? file.primary
                       : present ? open_file(path(), O_RDWR) : open_file(path(), O_RDWR | O_CREAT | O_EXCL, 0666);

    if (file.primary < 0) {
        LOG_ERROR("ER1501", "Waypoint file %s could not be opened", path());
        return false;
    }

    header.setFileDescriptors(file);
    record.setFileDescriptors(file);
    header.reset();
    header.read();

    // A file just made holds nothing: it gets its header. One that holds anything must have a sound header
    const off_t length = lseek(file.primary, 0, SEEK_END);

    if (length == 0) {
        return startEmpty();
    }

    if (header.getState() != RecordState::Synced || header.getFileType() != FILE_TYPE_WAYPOINTS) {
        LOG_ERROR("ER1502", "Waypoint file %s has no sound header; the file check and repair see to it", path());
        end();
        return false;
    }

    open = true;
    return true;
}

void WaypointFile::end() {
    close_own_file(file);
    open = false;
}

bool WaypointFile::startEmpty() {
    header.reset();
    header.setFileType(FILE_TYPE_WAYPOINTS);
    header.setNumSlots(0);
    header.setNumDeleted(0);
    header.setNextNumber(1);

    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1503", "Waypoint file %s: the header of a new file could not be written", path());
        end();
        return false;
    }

    LOG_STATUS("Waypoint file %s made, empty", path());
    open = true;
    return true;
}

uint32_t WaypointFile::slotCount() const {
    return open ? header.getNumSlots() : 0;
}

uint32_t WaypointFile::deletedCount() const {
    return open ? header.getNumDeleted() : 0;
}

// Every header saved carries the write mark of this boot
bool WaypointFile::saveHeader() {
    header.markWrite();
    header.saveInto(file.primary);

    return header.getState() == RecordState::Synced;
}

bool WaypointFile::saveRecord(const waypoint_t &waypoint) {
    record.reset();
    waypoint_into_record(waypoint, record);
    record.saveInto(file.primary);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1504", "Waypoint file %s: slot %lu could not be written", path(), (unsigned long) waypoint.slot);
        return false;
    }

    return true;
}

bool WaypointFile::get(const uint32_t slot, waypoint_t *waypoint) {
    if (!open || slot >= header.getNumSlots()) {
        return false;
    }

    record.reset();
    record.readAt(slot);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1505", "Waypoint file %s: slot %lu is not sound", path(), (unsigned long) slot);
        return false;
    }

    waypoint_from_record(record, waypoint);
    return true;
}

// The first deleted slot, or a new one at the end; the header counts it taken
bool WaypointFile::freeSlot(uint32_t *slot) {
    const uint32_t slots = header.getNumSlots();
    waypoint_t found;

    for (uint32_t candidate = 0; candidate < slots && header.getNumDeleted() > 0; candidate++) {
        const bool read = get(candidate, &found);

        if (read && found.deleted) {
            *slot = candidate;
            header.setNumDeleted(header.getNumDeleted() - 1);
            return true;
        }
    }

    *slot = slots;
    header.setNumSlots(slots + 1);
    return true;
}

bool WaypointFile::add(waypoint_t *waypoint, const uint32_t placeNumber) {
    if (!open) {
        return false;
    }

    const write_mark_t mark = current_write_mark();

    const bool place = is_place_number(placeNumber);
    freeSlot(&waypoint->slot);
    waypoint->number = place ? placeNumber : header.getNextNumber();
    waypoint->deleted = false;
    waypoint->creator = { mark.device, mark.boot, madeThisBoot++ };
    waypoint->version = 1;
    waypoint->changed = mark;
    header.setNextNumber(place ? header.getNextNumber() : waypoint->number + 1);

    // The line first, then the header that counts it
    const bool written = saveRecord(*waypoint) && saveHeader();

    if (written) {
        LOG_STATUS("Waypoint WP%lu %s added in slot %lu", (unsigned long) waypoint->number, waypoint->name.buffer,
                   (unsigned long) waypoint->slot);
    }

    return written;
}

bool WaypointFile::change(waypoint_t *waypoint) {
    waypoint_t held;
    const bool found = get(waypoint->slot, &held);

    if (!found || held.deleted) {
        LOG_ERROR("ER1506", "Waypoint file %s: no waypoint in slot %lu to change", path(),
                  (unsigned long) waypoint->slot);
        return false;
    }

    // What makes it this waypoint is kept; what was changed, and when, is recorded
    waypoint->number = held.number;
    waypoint->creator = held.creator;
    waypoint->deleted = false;
    waypoint->version = held.version + 1;
    waypoint->changed = current_write_mark();

    return saveRecord(*waypoint) && saveHeader();
}

bool WaypointFile::remove(const uint32_t slot) {
    waypoint_t held;
    const bool found = get(slot, &held);

    if (!found) {
        return false;
    }

    if (held.deleted) {
        return true;
    }

    held.deleted = true;
    held.version++;
    held.changed = current_write_mark();

    const bool written = saveRecord(held);

    if (!written) {
        return false;
    }

    header.setNumDeleted(header.getNumDeleted() + 1);
    const bool counted = saveHeader();

    if (counted) {
        LOG_STATUS("Waypoint WP%lu %s deleted, slot %lu free", (unsigned long) held.number, held.name.buffer,
                   (unsigned long) slot);
    }

    return counted;
}

bool WaypointFile::adopt(waypoint_t *waypoint, const bool replace) {
    waypoint_t held;
    const bool replaced = replace && get(waypoint->slot, &held);

    if (replace && !replaced) {
        return false;
    }

    // Over a deleted one, the slot is no longer free
    if (replaced) {
        waypoint->number = held.number;
        header.setNumDeleted(header.getNumDeleted() - (held.deleted && !waypoint->deleted ? 1 : 0));
    } else {
        freeSlot(&waypoint->slot);
        waypoint->number = header.getNextNumber();
        header.setNextNumber(waypoint->number + 1);
    }

    return saveRecord(*waypoint) && saveHeader();
}

// The file cut after its last slot, on both media
bool WaypointFile::cutAfter(const uint32_t slots) {
    const off_t length = (off_t) (WaypointsHeader::bufferLength + (size_t) slots * WaypointRecord::bufferLength);
    // Synced: the card's file system records the new length only then, for every other look at the file and after a
    // power cut
    const bool cut = ftruncate(file.primary, length) == 0 && fsync(file.primary) == 0;
    const bool mirrorCut = file.mirror < 0 || (ftruncate(file.mirror, length) == 0 && fsync(file.mirror) == 0);

    if (!cut || !mirrorCut) {
        LOG_ERROR("ER1507", "Waypoint file %s could not be cut to %lu slots", path(), (unsigned long) slots);
        return false;
    }

    return true;
}

bool WaypointFile::compact(uint32_t *moved) {
    waypoint_t last;
    uint32_t free = 0;
    *moved = 0;

    if (!open) {
        return false;
    }

    while (header.getNumDeleted() > 0 && header.getNumSlots() > 0) {
        const uint32_t lastSlot = header.getNumSlots() - 1;
        const bool lastRead = get(lastSlot, &last);

        if (!lastRead) {
            return false;
        }

        // A deleted slot at the end is dropped; a waypoint there moves into the first free slot before it
        if (!last.deleted) {
            waypoint_t candidate;

            while (free < lastSlot && get(free, &candidate) && !candidate.deleted) {
                free++;
            }

            // The header counts a deleted slot that is not there: nothing is moved over a waypoint
            if (free >= lastSlot) {
                LOG_ERROR("ER1508", "Waypoint file %s: the header counts %lu deleted, but no slot before %lu is",
                          path(), (unsigned long) header.getNumDeleted(), (unsigned long) lastSlot);
                return false;
            }

            last.slot = free;
            const bool written = saveRecord(last);

            if (!written) {
                return false;
            }

            (*moved)++;
        }

        // After each move the header no longer counts the end: a cut short leaves a sound file, the move done again
        header.setNumSlots(lastSlot);
        header.setNumDeleted(header.getNumDeleted() - 1);

        const bool counted = saveHeader();

        if (!counted) {
            return false;
        }
    }

    const bool cut = cutAfter(header.getNumSlots());

    LOG_STATUS("Waypoint file %s compacted: %lu moved, %lu slots", path(), (unsigned long) *moved,
               (unsigned long) header.getNumSlots());
    return cut;
}


// ************** Merging

// A waypoint of the file merged into: who it is, where, and its name as the index sees it
typedef struct merge_entry_t {
    waypoint_identity_t identity;
    uint32_t slot;
    char key[FILE_STRING_LENGTH + 1];
} merge_entry_t;

// A name as the index sees it: letters in upper case, digits and _ - / . kept, the rest left out (autocomplete-tree.md)
static void name_key(const file_string &name, char *key) {
    size_t length = 0;

    for (size_t n = 0; n < FILE_STRING_LENGTH && name.buffer[n] != 0; n++) {
        const char c = (char) toupper((unsigned char) name.buffer[n]);
        const bool kept = isalnum((unsigned char) c) || c == '_' || c == '-' || c == '/' || c == '.';

        if (kept) {
            key[length++] = c;
        }
    }

    key[length] = 0;
}

// Whether another waypoint than the one in slot has this name, as the index sees it
static bool name_taken(const merge_entry_t *table, const uint32_t count, const file_string &name, const uint32_t slot) {
    char key[FILE_STRING_LENGTH + 1];
    name_key(name, key);
    bool taken = false;

    for (uint32_t n = 0; n < count; n++) {
        taken = taken || (table[n].slot != slot && strcmp(table[n].key, key) == 0);
    }

    return taken;
}

// A name no other waypoint has: the name itself, or with -2, -3 ... cut short where it must to fit
static file_string unique_name(const merge_entry_t *table, const uint32_t count, const file_string &name,
                               const uint32_t slot) {
    file_string candidate = name;

    for (int suffix = 2; suffix < 1000 && name_taken(table, count, candidate, slot); suffix++) {
        char ending[8];
        const int endingLength = snprintf(ending, sizeof(ending), "-%d", suffix);
        const size_t kept = strnlen(name.buffer, FILE_STRING_LENGTH);
        const size_t room = FILE_STRING_LENGTH - (size_t) endingLength;

        candidate = {};
        memcpy(candidate.buffer, name.buffer, kept < room ? kept : room);
        strcat(candidate.buffer, ending);
    }

    return candidate;
}

static int find_identity(const merge_entry_t *table, const uint32_t count, const waypoint_identity_t &identity) {
    for (uint32_t n = 0; n < count; n++) {
        if (same_identity(table[n].identity, identity)) {
            return (int) n;
        }
    }

    return -1;
}

static bool wrap_merge(WaypointFile &from, WaypointFile &into, merge_entry_t *table, uint32_t count,
                       uint32_t *added, uint32_t *updated) {
    waypoint_t incoming;
    waypoint_t held;

    for (uint32_t slot = 0; slot < from.slotCount(); slot++) {
        const bool read = from.get(slot, &incoming);

        // A deleted one there deletes nothing here; one that cannot be read is left out, logged where it was read. The
        // places there are that device's, not this one's. A route-only one comes with its route, copied for it alone
        // (merge_routes), never shared with a route here
        if (!read || incoming.deleted || is_place_number(incoming.number) || incoming.routeOnly) {
            continue;
        }

        const int found = find_identity(table, count, incoming.creator);

        if (found >= 0) {
            const bool heldRead = into.get(table[found].slot, &held);
            const bool newer = heldRead && (held.deleted || incoming.version > held.version);

            if (!newer) {
                continue;
            }

            incoming.slot = table[found].slot;
            incoming.name = unique_name(table, count, incoming.name, incoming.slot);

            const bool replaced = into.adopt(&incoming, true);

            if (!replaced) {
                return false;
            }

            name_key(incoming.name, table[found].key);
            (*updated)++;
            continue;
        }

        incoming.name = unique_name(table, count, incoming.name, UINT32_MAX);
        incoming.provenance = WAYPOINT_MERGED;

        const bool adopted = into.adopt(&incoming, false);

        if (!adopted) {
            return false;
        }

        table[count].identity = incoming.creator;
        table[count].slot = incoming.slot;
        name_key(incoming.name, table[count].key);
        count++;
        (*added)++;
    }

    return true;
}

bool merge_waypoints(WaypointFile &from, WaypointFile &into, uint32_t *added, uint32_t *updated) {
    waypoint_t held;
    uint32_t count = 0;
    *added = 0;
    *updated = 0;

    // Room for every waypoint of into, and every one from may add
    const size_t capacity = (size_t) into.slotCount() + from.slotCount() + 1;
    merge_entry_t *table = (merge_entry_t *) malloc(capacity * sizeof(merge_entry_t));

    if (table == nullptr) {
        LOG_ERROR("ER1509", "Waypoints: no memory to merge %s into %s", from.path(), into.path());
        return false;
    }

    for (uint32_t slot = 0; slot < into.slotCount(); slot++) {
        const bool read = into.get(slot, &held);

        if (!read) {
            continue;
        }

        table[count].identity = held.creator;
        table[count].slot = slot;

        // A deleted one keeps its identity, to come back in its slot, but not its name
        if (held.deleted) {
            table[count].key[0] = 0;
        } else {
            name_key(held.name, table[count].key);
        }

        count++;
    }

    const bool merged = wrap_merge(from, into, table, count, added, updated);
    free(table);

    if (!merged) {
        LOG_ERROR("ER1510", "Waypoints: %s not merged whole into %s", from.path(), into.path());
        return false;
    }

    LOG_STATUS("Waypoints: %s merged into %s, %lu added, %lu updated", from.path(), into.path(),
               (unsigned long) *added, (unsigned long) *updated);
    return true;
}
