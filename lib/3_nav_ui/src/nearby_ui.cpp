#include "nearby_ui.h"
#include <collections.h>
#include <places.h>
#include <waypoint_library.h>
#include <location_hash.h>
#include <geodesy.h>
#include <angles.h>
#include <logging.h>
#include <string.h>

// Under the heading line, a place a line
static constexpr uint32_t NEARBY_WINDOW = SCREEN_LINES - 1;

void NearbyPlaces::enter() {
    state = LISTING;
    marked = 0;
    first = 0;

    const position_p place = fromOrigin ? places.origin() : places.destination();

    if (place.provenance == NOT_SET) {
        screen.message.show(parent, fromOrigin ? "No origin set" : "No destination set");
        return;
    }

    if (!hold_page_memory(nearby, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    around = place.position;
    screen.clearScreen();
    screen.println("Looking around...");
    screen.update();

    const unsigned long started = millis();
    nearby_start(nearby.get(), around.location);
    waypoint_t waypoint;
    const uint32_t slots = waypointLibrary.slotCount();

    // The navigator's own, by their distance: not those kept only for routes, nor the device's places, ORIGIN among
    // them
    for (uint32_t slot = 0; slot < slots; slot++) {
        const bool got = waypointLibrary.get(slot, &waypoint);

        if (got && !waypoint.deleted && !waypoint.routeOnly && !is_place_number(waypoint.number)) {
            nearby_add_near(nearby.get(), NEARBY_WAYPOINT, slot, waypoint.position.location);
        }
    }

    // The lights by their location index, each length's run read when it is shown; without a sound copy of it, every
    // light read, by its distance
    indexed = lights().locationPath(nearby->hash, &path);
    uint32_t lightsRead = 0;

    for (int length = 1; indexed && length <= path.deepest; length++) {
        nearby->pending[length] = path.length[length];
    }

    if (indexed) {
        lightsRead = readRun(path.deepest);
    }

    const uint32_t lightCount = !indexed && lights().present() ? lights().count() : 0;

    for (uint32_t slot = 0; slot < lightCount; slot++) {
        if (lights().get(slot, &waypoint, true)) {
            nearby_add_near(nearby.get(), NEARBY_LIGHT, slot, waypoint.position.location);
            lightsRead++;
        }
    }

    lights_done();
    // Opened at the widest view that fits on the screen: a place itself, alone at the deepest, is not the answer
    level = nearby_fitting(*nearby, NEARBY_WINDOW);
    LOG_STATUS("Nearby: %lu waypoint slots and %lu lights read in %lu ms, %s, opened at %d characters", (unsigned long)
               slots, (unsigned long) lightsRead, millis() - started, indexed ? "by the location index" :
               "every light, no location index", level);

    if (level < 1) {
        screen.message.show(parent, "Nothing near:\nno waypoints,\nno lights");
        return;
    }

    readLevel();
    draw();
}

/*
 * The run of the location index at a length, read and listed there. The deepest run lists, too, its places within the
 * reach of each longer length, as the tree goes no deeper: a longer hash's list is a part of the deepest's. The
 * number of lights read
 */
uint32_t NearbyPlaces::readRun(const int length) {
    waypoint_t waypoint;
    uint32_t entry = path.first[length];
    uint32_t slot = 0;
    bool last = false;
    uint32_t read = 0;

    nearby->pending[length] = 0;

    while (!last && lights().runEntry(entry, &slot, &last)) {
        if (lights().get(slot, &waypoint, true)) {
            nearby_keep(nearby.get(), length, NEARBY_LIGHT, slot, waypoint.position.location);

            if (length == path.deepest) {
                nearby_add_near(nearby.get(), NEARBY_LIGHT, slot, waypoint.position.location, length + 1);
            }

            read++;
        }

        entry++;
    }

    return read;
}

// The level shown read, where its run is still to read: a wide one, of thousands, takes some seconds
void NearbyPlaces::readLevel() {
    if (!indexed || level < 1 || level > path.deepest || nearby->pending[level] == 0) {
        return;
    }

    const unsigned long started = millis();

    if (nearby->pending[level] > NEARBY_WINDOW) {
        screen.clearScreen();
        screen.println("Looking wider...");
        screen.update();
    }

    const uint32_t read = readRun(level);
    lights_done();
    LOG_STATUS("Nearby: %lu lights of %d characters read in %lu ms", (unsigned long) read, level, millis() - started);
}

void NearbyPlaces::released() {
    nearby.reset();
}

// The places listed at the zoom: those kept of its cell
uint32_t NearbyPlaces::shown() const {
    return nearby->keptCount[level];
}

bool NearbyPlaces::read(const nearby_point_t &point, waypoint_t *waypoint) {
    return point.kind == NEARBY_LIGHT ? lights().get(point.slot, waypoint) : waypointLibrary.get(point.slot, waypoint);
}

// The distance in nautical miles, to a tenth below a hundred
static void format_distance(char *text, const size_t size, const double nm) {
    snprintf(text, size, nm < 99.95 ? "%.1f" : "%.0f", nm);
}

void NearbyPlaces::draw() {
    char heading[48];
    char size[16];
    const double cell = nearby_cell_nm(level);
    snprintf(size, sizeof(size), cell < 1 ? "%.1fnm" : "%.0fnm", cell);

    // The cell, as the eye counts it, how many it lists, and its side where there is room
    snprintf(heading, sizeof(heading), "%.*s %lu ~%s", level, nearby->hash.buffer,
             (unsigned long) nearby->count[level], size);

    if (strlen(heading) > 20) {
        snprintf(heading, sizeof(heading), "%.*s %lu", level, nearby->hash.buffer,
                 (unsigned long) nearby->count[level]);
    }

    screen.clearScreen();
    screen.printf("%.20s\n", heading);
    waypoint_t waypoint;
    const nearby_point_t *kept = nearby->kept[level];

    for (uint32_t n = first; n < first + NEARBY_WINDOW && n < shown(); n++) {
        char distance[12];
        format_distance(distance, sizeof(distance), kept[n].distance / RADIANS_PER_NM);
        const bool got = read(kept[n], &waypoint);
        screen.printf("%s%c%-12.12s%6s%s", n == marked ? "▶" : " ", kept[n].kind == NEARBY_LIGHT ? '*' : ' ',
                      got ? waypoint.name.buffer : "? not readable", distance,
                      n + 1 < first + NEARBY_WINDOW && n + 1 < shown() ? "\n" : "");
    }

    lights_done();
    screen.update();
}

bool NearbyPlaces::notifyCharacter(const char c) {
    if (state == SHOWING) {
        if (c == '1' || c == '2') {
            setPlace(c == '1');
        }

        return false;
    }

    // q a character more, as far as the longest a place is listed at; w a character less, as far as a face of the cube
    const bool in = (c == 'q' || c == 'Q') && level < nearby_deepest(*nearby);
    const bool out = (c == 'w' || c == 'W') && level > 1;

    if (in || out) {
        level += in ? 1 : -1;
        marked = 0;
        first = 0;
        readLevel();
        draw();
        return false;
    }

    const int32_t step = arrow_step(c) + page_step(c) * (int32_t) NEARBY_WINDOW;

    if (step == 0 || shown() == 0) {
        return false;
    }

    const int64_t moved = (int64_t) marked + step;
    marked = moved < 0 ? 0 : moved >= shown() ? shown() - 1 : (uint32_t) moved;
    first = marked < first ? marked : marked >= first + NEARBY_WINDOW ? marked + 1 - NEARBY_WINDOW : first;
    draw();
    return false;
}

void NearbyPlaces::notifyEnter() {
    if (state != LISTING || marked >= shown()) {
        return;
    }

    const nearby_point_t &point = nearby->kept[level][marked];
    const bool got = read(point, &chosen);
    lights_done();

    if (!got) {
        LOG_ERROR("ER0801", "Nearby: the %s in slot %lu could not be read", point.kind == NEARBY_LIGHT ? "light" :
                  "waypoint", (unsigned long) point.slot);
        return;
    }

    chosenKind = point.kind;
    state = SHOWING;
    drawChosen();
}

void NearbyPlaces::notifyEsc() {
    if (state == SHOWING) {
        state = LISTING;
        draw();
        return;
    }

    leaveView();
}

// The place marked: its number and name, its character, its position, the rhumb line to it from the origin
void NearbyPlaces::drawChosen() {
    char positionText[32];
    char bearing[16];
    char distance[12];
    double course = 0;
    double nm = 0;
    format_position(positionText, sizeof(positionText), chosen.position);
    loxodrome_course_distance(around, chosen.position, &course, &nm);
    format_bearing(bearing, sizeof(bearing), course);
    format_distance(distance, sizeof(distance), nm);

    screen.clearScreen();
    screen.printf("%sWP%lu %s\n", chosenKind == NEARBY_LIGHT ? "*" : "", (unsigned long) chosen.number,
                  chosen.name.buffer);
    screen.printf("%s\n", chosen.description.buffer[0] != 0 ? chosen.description.buffer
                                                            : chosenKind == NEARBY_LIGHT ? "Character unknown" : "");
    screen.printf("%s\n", positionText);
    screen.printf("%s %s nm\n", bearing, distance);
    screen.println("1: Origin");
    screen.print("2: Destination");
    screen.update();
}

// The place chosen fills the origin, or the destination, as Find does: a light with its character and a collection's
// provenance, a waypoint of the navigator's with its own
void NearbyPlaces::setPlace(const bool origin) {
    char text[MESSAGE_LENGTH];
    const waypoint_provenance_t source = chosenKind == NEARBY_LIGHT ? WAYPOINT_COLLECTION : chosen.provenance;
    const bool saved = origin ? places.setOrigin(chosen.position, PROVIDED, source, chosen.description)
                              : places.setDestination(chosen.position, PROVIDED, source, chosen.description);
    snprintf(text, sizeof(text), "%s\n%s\n%.21s%s", origin ? "Origin:" : "Destination:", chosen.name.buffer,
             chosen.description.buffer, saved ? "" : "\nNOT saved");
    screen.message.show(parent, text, chosen.position);
}
