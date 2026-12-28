#include "nearby_ui.h"
#include <collections.h>
#include <places.h>
#include <waypoint_library.h>
#include <location_hash.h>
#include <geodesy.h>
#include <angles.h>
#include <headings.h>
#include <logging.h>
#include <string.h>

// Under the heading line, a place a line
static constexpr uint32_t NEARBY_WINDOW = SCREEN_LINES - 1;

void NearbyPlaces::enter() {
    state = LISTING;
    marked = 0;
    first = 0;
    search.only = NearbySearch::EVERY_KIND;

    const position_p place = fromOrigin ? places.origin() : places.destination();

    if (place.provenance == NOT_SET) {
        screen.message.show(parent, fromOrigin ? "No origin set" : "No destination set");
        return;
    }

    if (!hold_page_memory(search.nearby, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    search.around = place.position;
    screen.clearScreen();
    screen.println("Looking around...");
    screen.update();
    search.collect();
    // Opened at the widest view that fits on the screen: a place itself, alone at the deepest, is not the answer
    level = nearby_fitting_from(*search.nearby, NEARBY_WINDOW, search.widestOfAll());

    if (level < 1) {
        screen.message.show(parent, "Nothing near:\nno waypoints,\nno charted places");
        return;
    }

    readLevel();
    draw();
}

NearbySearch::NearbySearch() : library(&waypointLibrary) { }

// The widest length at which every kind the filter lists is listed: the aids only from 7 (listed_from), so that a
// view opened wider does not leave them out unseen; w zooms out past it
int NearbySearch::widestOfAll() const {
    int widest = 1;

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        const int from = COLLECTIONS[number].listedFrom;
        widest = listed(NEARBY_COLLECTION + number) && from > widest ? from : widest;
    }

    return widest;
}

bool NearbySearch::listed(const nearby_kind_t kind) const {
    return only == EVERY_KIND || only == kind;
}

/*
 * The places near, of the kinds the filter lists: the navigator's own by their distance, not those kept only for
 * routes, nor the device's places, ORIGIN among them; each collection's by its location index, each length's run read
 * when it is shown, or without a sound copy of it every place of it, by its distance
 */
void NearbySearch::collect() {
    const unsigned long started = millis();
    nearby_start(nearby.get(), around.location);
    waypoint_t waypoint;
    const uint32_t slots = listed(NEARBY_WAYPOINT) ? library->slotCount() : 0;

    for (uint32_t slot = 0; slot < slots; slot++) {
        const bool got = library->get(slot, &waypoint);

        if (got && !waypoint.deleted && !waypoint.routeOnly && !is_place_number(waypoint.number)) {
            nearby_add_near(nearby.get(), NEARBY_WAYPOINT, slot, waypoint.position.location);
        }
    }

    uint32_t placesRead = 0;
    uint8_t unindexed = 0;
    memset(runPending, 0, sizeof(runPending));

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        indexed[number] = true;
        path[number] = {};
        placesRead += listed(NEARBY_COLLECTION + number) ? readCollection(number) : 0;
        unindexed += indexed[number] ? 0 : 1;
    }

    collections_done();
    LOG_STATUS("Nearby: %lu waypoint slots and %lu places of %u collections read in %lu ms, %u of them without a "
               "location index; listed: %s", (unsigned long) slots, (unsigned long) placesRead,
               (unsigned) COLLECTION_COUNT, millis() - started, (unsigned) unindexed, filter_label(only));
}

// One collection's places: by its location index, its deepest run now and the others' lengths still to read; else
// every place of it, by its distance. The number read
uint32_t NearbySearch::readCollection(const uint8_t number) {
    Collection &places = collection(number);
    path[number] = {};
    const uint8_t from = COLLECTIONS[number].listedFrom;
    indexed[number] = places.locationPath(nearby->hash, from, &path[number]);

    for (int length = from; indexed[number] && length <= path[number].deepest; length++) {
        nearby->pending[length] += path[number].length[length];
        runPending[number][length] = true;
    }

    // Nothing of it here as far as it is listed: an empty sea, or a cell wider than its use
    if (indexed[number]) {
        return path[number].deepest >= from ? readRun(number, path[number].deepest) : 0;
    }

    waypoint_t waypoint;
    const uint32_t count = places.present() ? places.count() : 0;
    uint32_t read = 0;

    for (uint32_t slot = 0; slot < count; slot++) {
        if (places.get(slot, &waypoint, true)) {
            nearby_add_near(nearby.get(), NEARBY_COLLECTION + number, slot, waypoint.position.location, from);
            read++;
        }
    }

    places.close();
    return read;
}

/*
 * The run of a collection's location index at a length, read and listed there. The deepest run lists, too, its places
 * within the reach of each longer length, as the tree goes no deeper: a longer hash's list is a part of the deepest's.
 * The number of places read
 */
uint32_t NearbySearch::readRun(const uint8_t number, const int length) {
    Collection &places = collection(number);
    waypoint_t waypoint;
    uint32_t entry = path[number].first[length];
    uint32_t slot = 0;
    bool last = false;
    uint32_t read = 0;
    const nearby_kind_t kind = NEARBY_COLLECTION + number;

    // No longer pending, whatever is found readable
    nearby->pending[length] -= runPending[number][length] ? path[number].length[length] : 0;
    runPending[number][length] = false;

    while (!last && places.runEntry(entry, &slot, &last)) {
        if (places.get(slot, &waypoint, true)) {
            nearby_keep(nearby.get(), length, kind, slot, waypoint.position.location);

            if (length == path[number].deepest) {
                nearby_add_near(nearby.get(), kind, slot, waypoint.position.location, length + 1);
            }

            read++;
        }

        entry++;
    }

    places.close();
    return read;
}

// A level's runs still to read, read: a wide one, of thousands, takes some seconds
uint32_t NearbySearch::readLevel(const int level) {
    if (level < 1 || level >= NEARBY_LEVELS || nearby->pending[level] == 0) {
        return 0;
    }

    const unsigned long started = millis();
    uint32_t read = 0;

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        read += runPending[number][level] ? readRun(number, level) : 0;
    }

    collections_done();
    LOG_STATUS("Nearby: %lu places of %d characters read in %lu ms", (unsigned long) read, level, millis() - started);
    return read;
}

uint32_t NearbySearch::shown(const int level) const {
    return level >= 1 && level < NEARBY_LEVELS ? nearby->keptCount[level] : 0;
}

bool NearbySearch::read(const nearby_point_t &point, waypoint_t *waypoint) const {
    return point.kind >= NEARBY_COLLECTION ? collection(point.kind - NEARBY_COLLECTION).get(point.slot, waypoint)
                                           : library->get(point.slot, waypoint);
}

const char *NearbySearch::filter_label(const nearby_kind_t kind) {
    if (kind == EVERY_KIND) {
        return "all";
    }

    const bool charted = kind >= NEARBY_COLLECTION && kind - NEARBY_COLLECTION < COLLECTION_COUNT;
    return charted ? COLLECTIONS[kind - NEARBY_COLLECTION].label : "Own";
}

// The level shown read, saying so where many are still to read
void NearbyPlaces::readLevel() {
    if (level >= 1 && level < NEARBY_LEVELS && search.nearby->pending[level] > NEARBY_WINDOW) {
        screen.clearScreen();
        screen.println("Looking wider...");
        screen.update();
    }

    search.readLevel(level);
}

void NearbyPlaces::released() {
    search.nearby.reset();
}

// The places listed at the zoom: those kept of its cell
uint32_t NearbyPlaces::shown() const {
    return search.shown(level);
}

// The filter's next: every kind, the navigator's own, then each collection alone, then every kind again; read again,
// at the length shown where it still lists any, else the widest view that fits
void NearbyPlaces::nextFilter() {
    const nearby_kind_t only = search.only;
    search.only = only == NearbySearch::EVERY_KIND ? NEARBY_WAYPOINT
                : only + 1 < NEARBY_COLLECTION + COLLECTION_COUNT ? (nearby_kind_t) (only + 1)
                : NearbySearch::EVERY_KIND;
    marked = 0;
    first = 0;
    screen.clearScreen();
    screen.printf("Listing: %s\n", search.only == NearbySearch::EVERY_KIND ? "every kind"
                                                                           : NearbySearch::filter_label(search.only));
    screen.update();
    search.collect();
    const nearby_t &nearby = *search.nearby;
    const int deepest = nearby_deepest(nearby);
    level = level > deepest ? deepest : level;
    const bool empty = level < 1 || nearby.count[level] + nearby.pending[level] == 0;
    level = empty ? nearby_fitting_from(nearby, NEARBY_WINDOW, search.widestOfAll()) : level;
    readLevel();
    draw();
}

const char *nearby_mark(const nearby_kind_t kind, const char *description) {
    const bool charted = kind >= NEARBY_COLLECTION && kind - NEARBY_COLLECTION < COLLECTION_COUNT;
    return charted ? place_mark(kind - NEARBY_COLLECTION, description) : " ";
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

    // The cell, as the eye counts it, how many it lists, and its side where there is room; the filter first, where it
    // lists one kind alone
    const bool filtered = search.only != NearbySearch::EVERY_KIND;
    const char *kind = filtered ? NearbySearch::filter_label(search.only) : "";
    const int shownLevel = level < 1 ? 0 : level;
    const unsigned long count = shownLevel > 0 ? (unsigned long) search.nearby->count[shownLevel] : 0;
    snprintf(heading, sizeof(heading), "%s%s%.*s %lu ~%s", kind, filtered ? " " : "",
             shownLevel, search.nearby->hash.buffer, count, size);

    if (strlen(heading) > 20) {
        snprintf(heading, sizeof(heading), "%s%s%.*s %lu", kind, filtered ? " " : "",
                 shownLevel, search.nearby->hash.buffer, count);
    }

    // Nothing of the kind near at all: the kind alone
    if (shownLevel == 0) {
        snprintf(heading, sizeof(heading), "%s", NearbySearch::filter_label(search.only));
    }

    screen.clearScreen();
    screen.printf("%.20s%s", heading, shown() > 0 ? "\n" : "");

    if (shown() == 0) {
        screen.print("\nNone of these near\nTab: another kind");
    }
    waypoint_t waypoint;
    const nearby_point_t *kept = search.nearby->kept[level];

    for (uint32_t n = first; n < first + NEARBY_WINDOW && n < shown(); n++) {
        char distance[12];
        format_distance(distance, sizeof(distance), kept[n].distance / RADIANS_PER_NM);
        const bool got = search.read(kept[n], &waypoint);
        screen.printf("%s%s%-12.12s%6s%s", n == marked ? "▶" : " ",
                      nearby_mark(kept[n].kind, got ? waypoint.description.buffer : ""),
                      got ? waypoint.name.buffer : "? not readable", distance,
                      n + 1 < first + NEARBY_WINDOW && n + 1 < shown() ? "\n" : "");
    }

    collections_done();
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
    const bool in = (c == 'q' || c == 'Q') && level < nearby_deepest(*search.nearby);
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

// Tab lists one kind alone, then the next (the user, 2026-12-19: with three collections a port's list fills with aids;
// Tab, found without looking, as the kinds would be tabs on a larger screen)
void NearbyPlaces::notifyTab() {
    if (state == LISTING) {
        nextFilter();
    }
}

void NearbyPlaces::notifyEnter() {
    if (state != LISTING || marked >= shown()) {
        return;
    }

    const nearby_point_t &point = search.nearby->kept[level][marked];
    const bool got = search.read(point, &chosen);
    collections_done();

    if (!got) {
        LOG_ERROR("ER0801", "Nearby: the %s in slot %lu could not be read",
                  point.kind >= NEARBY_COLLECTION ? COLLECTIONS[point.kind - NEARBY_COLLECTION].label : "waypoint",
                  (unsigned long) point.slot);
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
    loxodrome_course_distance(search.around, chosen.position, &course, &nm);
    format_heading(bearing, sizeof(bearing), course, search.around);
    format_distance(distance, sizeof(distance), nm);

    screen.clearScreen();
    const bool charted = chosenKind >= NEARBY_COLLECTION;
    // The name alone on the first line, so that it never breaks: a charted place's number is never used, and an own
    // waypoint's goes on the line under it where it has no description
    char number[16];
    snprintf(number, sizeof(number), "WP%lu", (unsigned long) chosen.number);
    screen.printf("%s%s\n", charted ? place_mark(chosenKind - NEARBY_COLLECTION, chosen.description.buffer) : "",
                  chosen.name.buffer);
    screen.printf("%s\n", chosen.description.buffer[0] != 0 ? chosen.description.buffer
                                                            : charted ? "Character unknown" : number);
    screen.printf("%s\n", positionText);
    screen.printf("%s %s nm\n", bearing, distance);
    screen.println("1: Origin");
    screen.print("2: Destination");
    screen.update();
}

// The place chosen fills the origin, or the destination, as Find does: a collection's with its description and a
// collection's provenance, a waypoint of the navigator's with its own
void NearbyPlaces::setPlace(const bool origin) {
    char text[MESSAGE_LENGTH];
    const waypoint_provenance_t source = chosenKind >= NEARBY_COLLECTION ? WAYPOINT_COLLECTION : chosen.provenance;
    const bool saved = origin ? places.setOrigin(chosen.position, PROVIDED, source, chosen.description)
                              : places.setDestination(chosen.position, PROVIDED, source, chosen.description);
    snprintf(text, sizeof(text), "%s\n%s\n%.21s%s", origin ? "Origin:" : "Destination:", chosen.name.buffer,
             chosen.description.buffer, saved ? "" : "\nNOT saved");
    screen.message.show(parent, text, chosen.position);
}
