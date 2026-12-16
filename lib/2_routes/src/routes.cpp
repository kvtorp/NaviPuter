#include "routes.h"
#include <waypoints.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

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


// A waypoint by its number and identity, for the translation of a point's number
typedef struct waypoint_key_t {
    waypoint_identity_t identity;
    uint32_t number;
} waypoint_key_t;

// A route of the file merged into: who it is, where, its version
typedef struct route_key_t {
    waypoint_identity_t identity;
    uint32_t slot;
    uint32_t version;
} route_key_t;

// The waypoints of a file that are not deleted, by number and identity; nullptr if there is no memory
static waypoint_key_t *waypoint_keys(WaypointFile &file, uint32_t *count) {
    waypoint_t waypoint;
    *count = 0;
    waypoint_key_t *keys = (waypoint_key_t *) malloc(((size_t) file.slotCount() + 1) * sizeof(waypoint_key_t));

    for (uint32_t slot = 0; keys != nullptr && slot < file.slotCount(); slot++) {
        const bool read = file.get(slot, &waypoint);

        if (read && !waypoint.deleted) {
            keys[*count].identity = waypoint.creator;
            keys[*count].number = waypoint.number;
            (*count)++;
        }
    }

    return keys;
}

// A waypoint's number in from, as the number of the same waypoint in into; false if either has none
static bool translate(const waypoint_key_t *from, const uint32_t fromCount, const waypoint_key_t *into,
                      const uint32_t intoCount, const uint32_t number, uint32_t *translated) {
    int found = -1;

    for (uint32_t n = 0; n < fromCount && found < 0; n++) {
        found = from[n].number == number ? (int) n : -1;
    }

    for (uint32_t n = 0; n < intoCount && found >= 0; n++) {
        if (same_identity(into[n].identity, from[found].identity)) {
            *translated = into[n].number;
            return true;
        }
    }

    return false;
}

// Where the files are in a merge, and what it did
typedef struct route_merge_t {
    RouteFile *from;
    RouteFile *into;
    waypoint_key_t *fromKeys;
    uint32_t fromCount;
    waypoint_key_t *intoKeys;
    uint32_t intoCount;
    route_key_t *routes;
    uint32_t routeCount;
    uint32_t *numbers;
    uint32_t added;
    uint32_t updated;
    uint32_t pointsLost;
} route_merge_t;

// The point headed for in the route replaced, followed here, as an index among the new points; ROUTE_NONE if none
static uint32_t heading_kept(route_merge_t &merge, const uint32_t slot, const uint32_t count) {
    route_t held;
    route_point_t heading;

    const bool followed = merge.into->getRoute(slot, &held) && held.active &&
                          merge.into->getPoint(held.heading, &heading);

    for (uint32_t n = 0; followed && n < count; n++) {
        if (merge.numbers[n] == heading.waypoint) {
            return n;
        }
    }

    return ROUTE_NONE;
}

static bool merge_route(route_merge_t &merge, route_t &incoming) {
    route_point_t point;
    uint32_t count = 0;
    uint32_t steps = 0;

    int found = -1;

    for (uint32_t n = 0; n < merge.routeCount && found < 0; n++) {
        found = same_identity(merge.routes[n].identity, incoming.creator) ? (int) n : -1;
    }

    if (found >= 0 && merge.routes[found].version >= incoming.version) {
        return true;
    }

    // Its points, as far as its list holds, each translated
    for (uint32_t at = incoming.first; at != ROUTE_NONE && steps < incoming.count; at = point.next, steps++) {
        const bool read = merge.from->getPoint(at, &point) && point.route == incoming.slot;

        if (!read) {
            LOG_ERROR("ER1621", "Routes: route R%lu %s of %s broken after %lu points; those taken", 
                      (unsigned long) incoming.number, incoming.name.buffer, merge.from->path(),
                      (unsigned long) steps);
            break;
        }

        const bool translated = translate(merge.fromKeys, merge.fromCount, merge.intoKeys, merge.intoCount,
                                          point.waypoint, &merge.numbers[count]);

        if (!translated) {
            LOG_ERROR("ER1622", "Routes: route %s, WP%lu of %s not among the waypoints merged; the point left out",
                      incoming.name.buffer, (unsigned long) point.waypoint, merge.from->path());
            merge.pointsLost++;
            continue;
        }

        count++;
    }

    // That device's following is not this one's
    const bool replace = found >= 0;
    incoming.slot = replace ? merge.routes[found].slot : ROUTE_NONE;
    incoming.heading = replace ? heading_kept(merge, incoming.slot, count) : ROUTE_NONE;
    incoming.active = incoming.heading != ROUTE_NONE;

    const bool adopted = merge.into->adoptRoute(&incoming, merge.numbers, count, replace);

    if (!adopted) {
        return false;
    }

    if (replace) {
        merge.routes[found].version = incoming.version;
        merge.updated++;
        return true;
    }

    merge.routes[merge.routeCount].identity = incoming.creator;
    merge.routes[merge.routeCount].slot = incoming.slot;
    merge.routes[merge.routeCount].version = incoming.version;
    merge.routeCount++;
    merge.added++;
    return true;
}

static bool wrap_merge_routes(route_merge_t &merge) {
    route_t route;

    for (uint32_t slot = 0; merge.into->findRoute(slot, &route); slot = route.slot + 1) {
        merge.routes[merge.routeCount].identity = route.creator;
        merge.routes[merge.routeCount].slot = route.slot;
        merge.routes[merge.routeCount].version = route.version;
        merge.routeCount++;
    }

    for (uint32_t slot = 0; merge.from->findRoute(slot, &route); slot = route.slot + 1) {
        const bool merged = merge_route(merge, route);

        if (!merged) {
            return false;
        }
    }

    return true;
}

bool merge_routes(RouteFile &from, RouteFile &into, WaypointFile &fromWaypoints, WaypointFile &intoWaypoints,
                  uint32_t *added, uint32_t *updated, uint32_t *pointsLost) {
    route_merge_t merge = {};
    merge.from = &from;
    merge.into = &into;
    merge.fromKeys = waypoint_keys(fromWaypoints, &merge.fromCount);
    merge.intoKeys = waypoint_keys(intoWaypoints, &merge.intoCount);
    // Room for every route of into and every one from may add; a route's points are at most from's slots
    merge.routes = (route_key_t *) malloc(((size_t) into.slotCount() + from.slotCount() + 1) * sizeof(route_key_t));
    merge.numbers = (uint32_t *) malloc(((size_t) from.slotCount() + 1) * sizeof(uint32_t));

    const bool memory = merge.fromKeys != nullptr && merge.intoKeys != nullptr && merge.routes != nullptr &&
                        merge.numbers != nullptr;
    const bool merged = memory && wrap_merge_routes(merge);

    free(merge.fromKeys);
    free(merge.intoKeys);
    free(merge.routes);
    free(merge.numbers);
    *added = merge.added;
    *updated = merge.updated;
    *pointsLost = merge.pointsLost;

    if (!memory) {
        LOG_ERROR("ER1623", "Routes: no memory to merge %s into %s", from.path(), into.path());
        return false;
    }

    if (!merged) {
        LOG_ERROR("ER1624", "Routes: %s not merged whole into %s", from.path(), into.path());
        return false;
    }

    LOG_STATUS("Routes: %s merged into %s, %lu added, %lu updated, %lu points left out", from.path(), into.path(),
               (unsigned long) merge.added, (unsigned long) merge.updated, (unsigned long) merge.pointsLost);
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
