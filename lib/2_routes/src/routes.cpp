#include "routes.h"
#include <waypoints.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <math.h>
#include <strings.h>

// Routes made in this boot, for the creator's sequence: with the device and the boot, never repeated
static uint16_t madeThisBoot = 0;


// ************** The file

bool RouteFile::begin() {
    end();

    // The device's own on both media; another, the one file. O_CREAT alone fails on the card: opened, or made
    const bool present = !own && file_exists(path());
    file = own ? open_own_file(path(), FILE_TYPE_ROUTES, true) : own_file_t();
    file.primary = own ? file.primary
                       : present ? open_file(path(), O_RDWR) : open_file(path(), O_RDWR | O_CREAT | O_EXCL, 0666);

    if (file.primary < 0) {
        LOG_ERROR("ER1601", "Route file %s could not be opened", path());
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

    if (header.getState() != RecordState::Synced || header.getFileType() != FILE_TYPE_ROUTES) {
        LOG_ERROR("ER1602", "Route file %s has no sound header; the file check and repair see to it", path());
        end();
        return false;
    }

    open = true;
    return true;
}

void RouteFile::end() {
    close_own_file(file);
    open = false;
}

bool RouteFile::startEmpty() {
    header.reset();
    header.setFileType(FILE_TYPE_ROUTES);
    header.setNumSlots(0);
    header.setNumFree(0);
    header.setNextNumber(1);

    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1603", "Route file %s: the header of a new file could not be written", path());
        end();
        return false;
    }

    LOG_STATUS("Route file %s made, empty", path());
    open = true;
    return true;
}

uint32_t RouteFile::slotCount() const {
    return open ? header.getNumSlots() : 0;
}

// Every header saved carries the write mark of this boot
bool RouteFile::saveHeader() {
    header.markWrite();
    header.saveInto(file.primary);

    return header.getState() == RecordState::Synced;
}


// ************** Lines

bool RouteFile::readLine(const uint32_t slot) {
    if (!open || slot >= header.getNumSlots()) {
        return false;
    }

    record.reset();
    record.readAt(slot);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1604", "Route file %s: slot %lu is not sound", path(), (unsigned long) slot);
        return false;
    }

    return true;
}

bool RouteFile::getRoute(const uint32_t slot, route_t *route) {
    const bool read = readLine(slot);

    if (!read || record.getKind() != ROUTE_LINE_ROUTE) {
        return false;
    }

    route->slot = record.getSlot();
    route->number = record.getRoute();
    route->name = record.getName();
    route->first = record.getPrevious();
    route->last = record.getNext();
    route->count = record.getCount();
    route->heading = record.getWaypoint();
    route->active = record.getActive() != 0;
    route->creator.device = ((uint64_t) record.getCreatorDeviceHigh() << 32) | record.getCreatorDeviceLow();
    route->creator.boot = record.getCreatorBoot();
    route->creator.sequence = record.getCreatorSequence();
    route->version = record.getVersion();
    route->changed.device = ((uint64_t) record.getChangedDeviceHigh() << 32) | record.getChangedDeviceLow();
    route->changed.boot = record.getChangedBoot();
    return true;
}

bool RouteFile::getPoint(const uint32_t slot, route_point_t *point) {
    const bool read = readLine(slot);

    if (!read || record.getKind() != ROUTE_LINE_POINT) {
        return false;
    }

    point->slot = record.getSlot();
    point->route = record.getRoute();
    point->previous = record.getPrevious();
    point->next = record.getNext();
    point->waypoint = record.getWaypoint();
    return true;
}

bool RouteFile::saveRoute(const route_t &route) {
    record.reset();
    record.placeAt(route.slot);
    record.setKind(ROUTE_LINE_ROUTE);
    record.setRoute(route.number);
    record.setPrevious(route.first);
    record.setNext(route.last);
    record.setWaypoint(route.heading);
    record.setCount(route.count);
    record.setName(route.name);
    record.setActive(route.active ? 1 : 0);
    record.setCreatorDeviceHigh((uint16_t) (route.creator.device >> 32));
    record.setCreatorDeviceLow((uint32_t) route.creator.device);
    record.setCreatorBoot(route.creator.boot);
    record.setCreatorSequence(route.creator.sequence);
    record.setVersion(route.version);
    record.setChangedDeviceHigh((uint16_t) (route.changed.device >> 32));
    record.setChangedDeviceLow((uint32_t) route.changed.device);
    record.setChangedBoot(route.changed.boot);
    record.saveInto(file.primary);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1605", "Route file %s: the route in slot %lu could not be written", path(),
                  (unsigned long) route.slot);
        return false;
    }

    return true;
}

bool RouteFile::savePoint(const route_point_t &point) {
    record.reset();
    record.placeAt(point.slot);
    record.setKind(ROUTE_LINE_POINT);
    record.setRoute(point.route);
    record.setPrevious(point.previous);
    record.setNext(point.next);
    record.setWaypoint(point.waypoint);
    record.saveInto(file.primary);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1606", "Route file %s: the point in slot %lu could not be written", path(),
                  (unsigned long) point.slot);
        return false;
    }

    return true;
}

bool RouteFile::saveFree(const uint32_t slot) {
    record.reset();
    record.placeAt(slot);
    record.setKind(ROUTE_LINE_FREE);
    record.setPrevious(ROUTE_NONE);
    record.setNext(ROUTE_NONE);
    record.setWaypoint(ROUTE_NONE);
    record.saveInto(file.primary);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1607", "Route file %s: slot %lu could not be freed", path(), (unsigned long) slot);
        return false;
    }

    return true;
}

// The route line saved as changed: its version raised, the change recorded
bool RouteFile::changeRoute(route_t &route) {
    route.version++;
    route.changed = current_write_mark();

    return saveRoute(route);
}

/*
 * The first free slot at or after from, or a new one at the end; the header, not yet saved, counts it taken. Slots
 * taken one after another before any is written are looked for each past the last
 */
void RouteFile::freeSlot(uint32_t *slot, const uint32_t from) {
    const uint32_t slots = header.getNumSlots();

    for (uint32_t candidate = from; candidate < slots && header.getNumFree() > 0; candidate++) {
        const bool read = readLine(candidate);

        if (read && record.getKind() == ROUTE_LINE_FREE) {
            *slot = candidate;
            header.setNumFree(header.getNumFree() - 1);
            return;
        }
    }

    *slot = slots;
    header.setNumSlots(slots + 1);
}


// ************** Routes and points

bool RouteFile::findRoute(const uint32_t from, route_t *route) {
    for (uint32_t slot = from; slot < slotCount(); slot++) {
        const bool found = getRoute(slot, route);

        if (found) {
            return true;
        }
    }

    return false;
}

bool RouteFile::addRoute(route_t *route) {
    if (!open) {
        return false;
    }

    const write_mark_t mark = current_write_mark();

    freeSlot(&route->slot);
    route->number = header.getNextNumber();
    route->first = ROUTE_NONE;
    route->last = ROUTE_NONE;
    route->count = 0;
    route->heading = ROUTE_NONE;
    route->active = false;
    route->creator = { mark.device, mark.boot, madeThisBoot++ };
    route->version = 1;
    route->changed = mark;
    header.setNextNumber(route->number + 1);

    // The line first, then the header that counts it
    const bool written = saveRoute(*route) && saveHeader();

    if (written) {
        LOG_STATUS("Route R%lu %s added in slot %lu", (unsigned long) route->number, route->name.buffer,
                   (unsigned long) route->slot);
    }

    return written;
}

bool RouteFile::insertPoint(const uint32_t routeSlot, const uint32_t after, const uint32_t waypoint,
                            route_point_t *point) {
    route_t route;
    route_point_t before;
    route_point_t following;

    const bool routeFound = getRoute(routeSlot, &route);
    const bool afterFound = after == ROUTE_NONE || (getPoint(after, &before) && before.route == routeSlot);

    if (!routeFound || !afterFound) {
        LOG_ERROR("ER1608", "Route file %s: no route in slot %lu with a point in slot %lu", path(),
                  (unsigned long) routeSlot, (unsigned long) after);
        return false;
    }

    const uint32_t nextSlot = after == ROUTE_NONE ? route.first : before.next;
    const bool nextFound = nextSlot == ROUTE_NONE || getPoint(nextSlot, &following);

    if (!nextFound) {
        LOG_ERROR("ER1609", "Route file %s: route R%lu links to slot %lu, which holds no point", path(),
                  (unsigned long) route.number, (unsigned long) nextSlot);
        return false;
    }

    point->route = routeSlot;
    point->previous = after;
    point->next = nextSlot;
    point->waypoint = waypoint;
    freeSlot(&point->slot);

    // The point first, pointing at its neighbours; then the one before it, then the one after, then the route
    bool written = savePoint(*point);

    if (after != ROUTE_NONE) {
        before.next = point->slot;
        written = written && savePoint(before);
    } else {
        route.first = point->slot;
    }

    if (nextSlot != ROUTE_NONE) {
        following.previous = point->slot;
        written = written && savePoint(following);
    } else {
        route.last = point->slot;
    }

    route.count++;
    written = written && changeRoute(route) && saveHeader();

    if (written) {
        LOG_STATUS("Route R%lu: WP%lu inserted in slot %lu, %lu points", (unsigned long) route.number,
                   (unsigned long) waypoint, (unsigned long) point->slot, (unsigned long) route.count);
    }

    return written;
}

bool RouteFile::removePoint(const uint32_t slot) {
    route_point_t point;
    route_point_t neighbour;
    route_t route;

    const bool found = getPoint(slot, &point) && getRoute(point.route, &route);

    if (!found) {
        LOG_ERROR("ER1610", "Route file %s: no point of a route in slot %lu", path(), (unsigned long) slot);
        return false;
    }

    // Each neighbour round it first, then the route, then the point freed: a cut leaves at worst a point no list holds
    bool written = true;

    if (point.previous != ROUTE_NONE) {
        written = getPoint(point.previous, &neighbour);
        neighbour.next = point.next;
        written = written && savePoint(neighbour);
    } else {
        route.first = point.next;
    }

    if (point.next != ROUTE_NONE) {
        written = written && getPoint(point.next, &neighbour);
        neighbour.previous = point.previous;
        written = written && savePoint(neighbour);
    } else {
        route.last = point.previous;
    }

    if (route.heading == slot) {
        route.heading = point.next;
        route.active = route.active && point.next != ROUTE_NONE;
    }

    route.count--;
    written = written && changeRoute(route) && saveFree(slot);
    header.setNumFree(header.getNumFree() + (written ? 1 : 0));
    written = written && saveHeader();

    if (written) {
        LOG_STATUS("Route R%lu: the point in slot %lu removed, %lu points", (unsigned long) route.number,
                   (unsigned long) slot, (unsigned long) route.count);
    }

    return written;
}

bool RouteFile::removeRoute(const uint32_t slot) {
    route_t route;
    route_point_t point;

    const bool found = getRoute(slot, &route);

    if (!found) {
        return false;
    }

    // The route line first: a cut then leaves points no route holds, never a route with points freed
    bool written = saveFree(slot);
    uint32_t freed = written ? 1 : 0;

    for (uint32_t at = route.first; at != ROUTE_NONE && written && freed <= route.count;) {
        const bool read = getPoint(at, &point) && point.route == slot;

        if (!read) {
            LOG_ERROR("ER1611", "Route file %s: route R%lu links to slot %lu, which holds none of its points", path(),
                      (unsigned long) route.number, (unsigned long) at);
            break;
        }

        written = saveFree(at);
        freed += written ? 1 : 0;
        at = point.next;
    }

    header.setNumFree(header.getNumFree() + freed);
    written = saveHeader() && written;

    if (written) {
        LOG_STATUS("Route R%lu %s removed, %lu slots freed", (unsigned long) route.number, route.name.buffer,
                   (unsigned long) freed);
    }

    return written;
}

bool RouteFile::setHeading(const uint32_t routeSlot, const uint32_t heading, const bool active) {
    route_t route;
    const bool found = getRoute(routeSlot, &route);

    if (!found) {
        return false;
    }

    // At most one route followed
    route_t other;

    for (uint32_t slot = 0; active && findRoute(slot, &other); slot = other.slot + 1) {
        if (other.slot == routeSlot || !other.active) {
            continue;
        }

        other.active = false;
        const bool stopped = saveRoute(other);

        if (!stopped) {
            return false;
        }
    }

    route.heading = heading;
    route.active = active && heading != ROUTE_NONE;

    return saveRoute(route) && saveHeader();
}

uint32_t RouteFile::pointsNaming(const uint32_t waypoint, const uint32_t except) {
    route_point_t point;
    uint32_t count = 0;

    for (uint32_t slot = 0; slot < slotCount(); slot++) {
        const bool found = slot != except && getPoint(slot, &point);
        count += found && point.waypoint == waypoint ? 1 : 0;
    }

    return count;
}


// ************** Merging and walking

bool RouteFile::adoptRoute(route_t *route, const uint32_t *waypoints, const uint32_t count, const bool replace) {
    route_t held;
    route_point_t point;

    const bool heldFound = replace && getRoute(route->slot, &held);

    if (!open || (replace && !heldFound)) {
        return false;
    }

    uint32_t *slots = (uint32_t *) malloc(((size_t) count + 1) * sizeof(uint32_t));

    if (slots == nullptr) {
        LOG_ERROR("ER1617", "Route file %s: no memory to take in a route of %lu points", path(), (unsigned long) count);
        return false;
    }

    // Every slot taken before any is written: each looked for past the one before. A new route's line takes the first
    // free slot, so every free one before it is taken
    uint32_t after = 0;

    if (replace) {
        route->number = held.number;
    } else {
        freeSlot(&route->slot);
        route->number = header.getNextNumber();
        header.setNextNumber(route->number + 1);
        after = route->slot + 1;
    }

    for (uint32_t n = 0; n < count; n++) {
        freeSlot(&slots[n], after);
        after = slots[n] + 1;
    }

    // The points first, then the header that counts their slots, then the route line that holds them
    bool written = true;

    for (uint32_t n = 0; n < count && written; n++) {
        point.slot = slots[n];
        point.route = route->slot;
        point.previous = n > 0 ? slots[n - 1] : ROUTE_NONE;
        point.next = n + 1 < count ? slots[n + 1] : ROUTE_NONE;
        point.waypoint = waypoints[n];
        written = savePoint(point);
    }

    const uint32_t headingIndex = route->heading;
    route->first = count > 0 ? slots[0] : ROUTE_NONE;
    route->last = count > 0 ? slots[count - 1] : ROUTE_NONE;
    route->count = count;
    route->heading = headingIndex < count ? slots[headingIndex] : ROUTE_NONE;
    route->active = route->active && route->heading != ROUTE_NONE;
    free(slots);

    written = written && saveHeader() && saveRoute(*route);

    // The old points freed, the route line no longer holding them
    uint32_t freed = 0;

    for (uint32_t at = held.first; replace && written && at != ROUTE_NONE && freed < held.count;) {
        const bool read = getPoint(at, &point) && point.route == route->slot;

        if (!read) {
            LOG_ERROR("ER1618", "Route file %s: route R%lu linked to slot %lu, which holds none of its points; the "
                      "rest left for the file check", path(), (unsigned long) held.number, (unsigned long) at);
            break;
        }

        written = saveFree(at);
        freed += written ? 1 : 0;
        at = point.next;
    }

    header.setNumFree(header.getNumFree() + freed);
    written = written && saveHeader();

    if (written) {
        LOG_STATUS("Route R%lu %s taken in, %lu points, version %lu", (unsigned long) route->number,
                   route->name.buffer, (unsigned long) count, (unsigned long) route->version);
    }

    return written;
}

// One route's list walked, its points marked reached; false if it does not hold together
bool RouteFile::walkRoute(const route_t &route, uint8_t *reached, uint32_t *points) {
    route_point_t point;
    uint32_t previous = ROUTE_NONE;
    uint32_t steps = 0;
    bool headingFound = route.heading == ROUTE_NONE;

    for (uint32_t at = route.first; at != ROUTE_NONE; at = point.next) {
        const bool read = steps < route.count && getPoint(at, &point) && reached[at] == 0;
        const bool linked = read && point.route == route.slot && point.previous == previous;

        if (!linked) {
            return false;
        }

        reached[at] = 1;
        headingFound = headingFound || at == route.heading;
        previous = at;
        steps++;
        (*points)++;
    }

    return steps == route.count && previous == route.last && headingFound;
}

bool RouteFile::walk(route_walk_t *walk, const bool tidy) {
    route_t route;
    route_point_t point;
    *walk = route_walk_t();

    if (!open) {
        return false;
    }

    const uint32_t slots = slotCount();
    // 1 reached along a list; 2 a route line whose list is broken
    uint8_t *reached = (uint8_t *) calloc((size_t) slots + 1, 1);

    if (reached == nullptr) {
        LOG_ERROR("ER1619", "Route file %s: no memory to walk %lu slots", path(), (unsigned long) slots);
        return false;
    }

    for (uint32_t slot = 0; findRoute(slot, &route); slot = route.slot + 1) {
        walk->routes++;
        const bool whole = walkRoute(route, reached, &walk->points);

        if (!whole) {
            LOG_ERROR("ER1620", "Route file %s: the list of route R%lu %s does not hold together", path(),
                      (unsigned long) route.number, route.name.buffer);
            walk->broken++;
            reached[route.slot] = 2;
        }
    }

    // The points no list reaches, and the free slots
    uint32_t freeSlots = 0;
    bool written = true;

    for (uint32_t slot = 0; slot < slots; slot++) {
        const bool lineRead = reached[slot] == 0 && readLine(slot);
        const uint8_t kind = lineRead ? record.getKind() : ROUTE_LINE_ROUTE;
        freeSlots += kind == ROUTE_LINE_FREE ? 1 : 0;

        const bool loose = kind == ROUTE_LINE_POINT && getPoint(slot, &point);

        if (!loose) {
            continue;
        }

        walk->loose++;

        // A point of a broken route is left, the route as it is, for the navigator to see
        const bool ofBroken = point.route < slots && reached[point.route] == 2;

        walk->freeable += ofBroken ? 0 : 1;

        if (!tidy || ofBroken) {
            continue;
        }

        written = written && saveFree(slot);
        walk->freed += written ? 1 : 0;
        freeSlots += written ? 1 : 0;
    }

    free(reached);
    walk->freeMiscounted = freeSlots != header.getNumFree();

    if (tidy && (walk->freeMiscounted || walk->freed > 0)) {
        header.setNumFree(freeSlots);
        written = written && saveHeader();
        walk->freeMiscounted = !written;
    }

    LOG_STATUS("Route file %s walked: %lu routes, %lu points, %lu broken, %lu points loose, %lu freed%s", path(),
               (unsigned long) walk->routes, (unsigned long) walk->points, (unsigned long) walk->broken,
               (unsigned long) walk->loose, (unsigned long) walk->freed,
               walk->freeMiscounted ? ", the header's count of free slots wrong" : "");
    return written;
}


// A waypoint by its number and identity, for the translation of a point's number, with where it is
typedef struct waypoint_key_t {
    waypoint_identity_t identity;
    uint32_t number;
    uint32_t slot;
    bool routeOnly;
    double latitude;
    double longitude;
} waypoint_key_t;

// Degrees: two waypoints closer than this, some 0.1 mm, are in the same place
static constexpr double SAME_PLACE = 1e-9;

static waypoint_key_t key_of(const waypoint_t &waypoint) {
    return { waypoint.creator, waypoint.number, waypoint.slot, waypoint.routeOnly, waypoint.position.latitude,
             waypoint.position.longitude };
}

/*
 * The waypoints of a file that are not deleted, by number and identity; nullptr if there is no memory. Room is made for
 * extra more, the copies a merge adds
 */
static waypoint_key_t *waypoint_keys(WaypointFile &file, uint32_t *count, const uint32_t extra = 0) {
    waypoint_t waypoint;
    *count = 0;
    waypoint_key_t *keys =
        (waypoint_key_t *) malloc(((size_t) file.slotCount() + extra + 1) * sizeof(waypoint_key_t));

    for (uint32_t slot = 0; keys != nullptr && slot < file.slotCount(); slot++) {
        const bool read = file.get(slot, &waypoint);

        if (read && !waypoint.deleted) {
            keys[(*count)++] = key_of(waypoint);
        }
    }

    return keys;
}

static int key_numbered(const waypoint_key_t *keys, const uint32_t count, const uint32_t number) {
    for (uint32_t n = 0; n < count; n++) {
        if (keys[n].number == number) {
            return (int) n;
        }
    }

    return -1;
}

static int key_of_identity(const waypoint_key_t *keys, const uint32_t count, const waypoint_identity_t &identity) {
    for (uint32_t n = 0; n < count; n++) {
        if (same_identity(keys[n].identity, identity)) {
            return (int) n;
        }
    }

    return -1;
}

static bool same_place(const waypoint_key_t &a, const waypoint_key_t &b) {
    return fabs(a.latitude - b.latitude) < SAME_PLACE && fabs(a.longitude - b.longitude) < SAME_PLACE;
}

// A point of the route coming in, as it would be here: where its waypoint is, and how it is had here
typedef struct incoming_point_t {
    waypoint_key_t place;           // Its waypoint, as from has it
    uint32_t number;                // Here: the same waypoint's number, or for a route-only one its copy's, once made
} incoming_point_t;

// Where the files are in a merge, and what it did
typedef struct route_merge_t {
    RouteFile *from;
    RouteFile *into;
    WaypointFile *fromWaypoints;
    WaypointFile *intoWaypoints;
    waypoint_key_t *fromKeys;
    uint32_t fromCount;
    waypoint_key_t *intoKeys;
    uint32_t intoCount;
    incoming_point_t *points;
    uint32_t *numbers;
    uint32_t added;
    uint32_t same;
    uint32_t pointsLost;
} route_merge_t;

/*
 * Whether a route here goes through the same places as the points coming in, in the same order: the same route, by
 * where it goes, whoever made it and whatever it is called
 */
static bool goes_the_same_way(route_merge_t &merge, const route_t &held, const uint32_t count) {
    route_point_t point;
    uint32_t steps = 0;

    if (held.count != count) {
        return false;
    }

    for (uint32_t at = held.first; at != ROUTE_NONE && steps < count; at = point.next, steps++) {
        const bool read = merge.into->getPoint(at, &point) && point.route == held.slot;
        const int found = read ? key_numbered(merge.intoKeys, merge.intoCount, point.waypoint) : -1;

        if (found < 0 || !same_place(merge.intoKeys[found], merge.points[steps].place)) {
            return false;
        }
    }

    return steps == count;
}

static bool same_route_here(route_merge_t &merge, const uint32_t count) {
    route_t held;

    for (uint32_t slot = 0; merge.into->findRoute(slot, &held); slot = held.slot + 1) {
        if (goes_the_same_way(merge, held, count)) {
            return true;
        }
    }

    return false;
}

static bool route_name_taken(RouteFile &routes, const file_string &name) {
    route_t held;

    for (uint32_t slot = 0; routes.findRoute(slot, &held); slot = held.slot + 1) {
        if (strncasecmp(held.name.buffer, name.buffer, FILE_STRING_LENGTH) == 0) {
            return true;
        }
    }

    return false;
}

// A name no route here has: the name itself, or with -2, -3 ... cut short where it must to fit, as the waypoints'
static file_string unique_route_name(RouteFile &routes, const file_string &name) {
    file_string candidate = name;

    for (int suffix = 2; suffix < 1000 && route_name_taken(routes, candidate); suffix++) {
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

/*
 * A route-only waypoint of from copied in as one of this device's own, for the route coming in alone: deleting that
 * route deletes it, so it is never shared, not even with a route here through the same waypoint
 */
static bool copy_route_only(route_merge_t &merge, incoming_point_t &incoming) {
    waypoint_t waypoint;
    const bool read = merge.fromWaypoints->get(incoming.place.slot, &waypoint);

    if (!read) {
        return false;
    }

    waypoint.provenance = WAYPOINT_MERGED;
    waypoint.routeOnly = true;

    const bool added = merge.intoWaypoints->add(&waypoint);

    if (!added) {
        return false;
    }

    incoming.number = waypoint.number;
    merge.intoKeys[merge.intoCount++] = key_of(waypoint);
    return true;
}

/*
 * A route of from: its points as far as its list holds, each found here, an ordinary waypoint by its identity, merged in
 * first; one in neither left out. Going the same way as a route here, it is that route, and nothing is done; else
 * added, its name made unique, its route-only waypoints copied for it
 */
static bool merge_route(route_merge_t &merge, route_t &incoming) {
    route_point_t point;
    uint32_t count = 0;
    uint32_t steps = 0;

    for (uint32_t at = incoming.first; at != ROUTE_NONE && steps < incoming.count; at = point.next, steps++) {
        const bool read = merge.from->getPoint(at, &point) && point.route == incoming.slot;

        if (!read) {
            LOG_ERROR("ER1621", "Routes: route R%lu %s of %s broken after %lu points; those taken",
                      (unsigned long) incoming.number, incoming.name.buffer, merge.from->path(),
                      (unsigned long) steps);
            break;
        }

        const int there = key_numbered(merge.fromKeys, merge.fromCount, point.waypoint);
        const bool routeOnly = there >= 0 && merge.fromKeys[there].routeOnly;
        const int here = there >= 0 && !routeOnly
                         ? key_of_identity(merge.intoKeys, merge.intoCount, merge.fromKeys[there].identity) : -1;

        if (there < 0 || (!routeOnly && here < 0)) {
            LOG_ERROR("ER1622", "Routes: route %s, WP%lu of %s not among the waypoints merged; the point left out",
                      incoming.name.buffer, (unsigned long) point.waypoint, merge.from->path());
            merge.pointsLost++;
            continue;
        }

        merge.points[count].place = merge.fromKeys[there];
        merge.points[count].number = routeOnly ? 0 : merge.intoKeys[here].number;
        count++;
    }

    if (same_route_here(merge, count)) {
        merge.same++;
        return true;
    }

    for (uint32_t n = 0; n < count; n++) {
        const bool copied = !merge.points[n].place.routeOnly || copy_route_only(merge, merge.points[n]);

        if (!copied) {
            LOG_ERROR("ER1626", "Routes: route %s, its route-only WP%lu could not be copied in",
                      incoming.name.buffer, (unsigned long) merge.points[n].place.number);
            return false;
        }

        merge.numbers[n] = merge.points[n].number;
    }

    // A new route here: that device's following is not this one's
    incoming.name = unique_route_name(*merge.into, incoming.name);
    incoming.slot = ROUTE_NONE;
    incoming.heading = ROUTE_NONE;
    incoming.active = false;

    const bool adopted = merge.into->adoptRoute(&incoming, merge.numbers, count, false);

    merge.added += adopted ? 1 : 0;
    return adopted;
}

// The routes of from read before any is added, so that one added is never met again
static bool wrap_merge_routes(route_merge_t &merge) {
    route_t route;

    for (uint32_t slot = 0; merge.from->findRoute(slot, &route); slot = route.slot + 1) {
        const bool merged = merge_route(merge, route);

        if (!merged) {
            return false;
        }
    }

    return true;
}

bool merge_routes(RouteFile &from, RouteFile &into, WaypointFile &fromWaypoints, WaypointFile &intoWaypoints,
                  uint32_t *added, uint32_t *same, uint32_t *pointsLost) {
    route_merge_t merge = {};
    merge.from = &from;
    merge.into = &into;
    merge.fromWaypoints = &fromWaypoints;
    merge.intoWaypoints = &intoWaypoints;
    merge.fromKeys = waypoint_keys(fromWaypoints, &merge.fromCount);
    // Room for a copy of every waypoint of from, as each may be a route's own
    merge.intoKeys = waypoint_keys(intoWaypoints, &merge.intoCount, fromWaypoints.slotCount());
    // A route's points are at most from's slots
    merge.points = (incoming_point_t *) malloc(((size_t) from.slotCount() + 1) * sizeof(incoming_point_t));
    merge.numbers = (uint32_t *) malloc(((size_t) from.slotCount() + 1) * sizeof(uint32_t));

    const bool memory = merge.fromKeys != nullptr && merge.intoKeys != nullptr && merge.points != nullptr &&
                        merge.numbers != nullptr;
    const bool merged = memory && wrap_merge_routes(merge);

    free(merge.fromKeys);
    free(merge.intoKeys);
    free(merge.points);
    free(merge.numbers);
    *added = merge.added;
    *same = merge.same;
    *pointsLost = merge.pointsLost;

    if (!memory) {
        LOG_ERROR("ER1623", "Routes: no memory to merge %s into %s", from.path(), into.path());
        return false;
    }

    if (!merged) {
        LOG_ERROR("ER1624", "Routes: %s not merged whole into %s", from.path(), into.path());
        return false;
    }

    LOG_STATUS("Routes: %s merged into %s, %lu added, %lu the same as one here, %lu points left out", from.path(),
               into.path(), (unsigned long) merge.added, (unsigned long) merge.same,
               (unsigned long) merge.pointsLost);
    return true;
}


// ************** Route-only waypoints no route names

static int compare_numbers(const void *a, const void *b) {
    const uint32_t x = *(const uint32_t *) a;
    const uint32_t y = *(const uint32_t *) b;

    return x < y ? -1 : x > y ? 1 : 0;
}

bool unused_route_only(RouteFile &routes, WaypointFile &waypoints, uint32_t **slots, uint32_t *count) {
    route_point_t point;
    waypoint_t waypoint;
    uint32_t namedCount = 0;
    *count = 0;
    *slots = nullptr;

    uint32_t *named = (uint32_t *) malloc(((size_t) routes.slotCount() + 1) * sizeof(uint32_t));
    uint32_t *unused = (uint32_t *) malloc(((size_t) waypoints.slotCount() + 1) * sizeof(uint32_t));

    if (named == nullptr || unused == nullptr) {
        free(named);
        free(unused);
        LOG_ERROR("ER1625", "Routes: no memory to look for route-only waypoints no route names");
        return false;
    }

    for (uint32_t slot = 0; slot < routes.slotCount(); slot++) {
        const bool found = routes.getPoint(slot, &point);

        if (found) {
            named[namedCount++] = point.waypoint;
        }
    }

    qsort(named, namedCount, sizeof(uint32_t), compare_numbers);

    for (uint32_t slot = 0; slot < waypoints.slotCount(); slot++) {
        const bool read = waypoints.get(slot, &waypoint);
        const bool routeOnly = read && waypoint.routeOnly && !waypoint.deleted;
        const bool isNamed = routeOnly &&
                             bsearch(&waypoint.number, named, namedCount, sizeof(uint32_t), compare_numbers) != nullptr;

        if (routeOnly && !isNamed) {
            unused[(*count)++] = slot;
        }
    }

    free(named);
    *slots = unused;
    return true;
}
