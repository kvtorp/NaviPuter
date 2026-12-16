#include "routes.h"
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

// Routes made in this boot, for the creator's sequence: with the device and the boot, never repeated
static uint16_t madeThisBoot = 0;


// ************** The file

bool RouteFile::begin() {
    end();

    // O_CREAT alone fails on the card: opened, or made
    file = open_own_file(path(), FILE_TYPE_ROUTES, true);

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

// The first free slot, or a new one at the end; the header, not yet saved, counts it taken
void RouteFile::freeSlot(uint32_t *slot) {
    const uint32_t slots = header.getNumSlots();

    for (uint32_t candidate = 0; candidate < slots && header.getNumFree() > 0; candidate++) {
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
