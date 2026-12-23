//
// Positions > Origin > Nearby, and Destination > Nearby (the user, 2026-12-18): the places near the origin or the
// destination, the navigator's own waypoints and those of every collection on the card, found by the location hash
// (nearby.h). The places kept only for routes, and the device's own (ORIGIN, DESTINATION, FIX), are left out.
//

#ifndef NAVIPUTER_NEARBY_UI_H
#define NAVIPUTER_NEARBY_UI_H

#include <screen.h>
#include <nearby.h>
#include <waypoint_types.h>
#include <file_formats_types.h>

/*
 * Nearby: the places listed at a cell of the origin's (or destination's) hash, nearest first, from the widest view
 * that fits on the screen. The heading line gives the cell and how many it lists; a collection's place is marked by
 * its collection's mark (a light *), the navigator's own by none; each place has its distance in nautical miles. q
 * zooms in, a character more, w out, a character less; the arrows move the mark, - and = a page. Enter shows the
 * place marked: its name, its character, its position, its course and distance from the origin, with 1 the origin,
 * 2 the destination, as Find does; Esc back to the list, and from the list out. Tab lists one kind alone, the
 * navigator's own, then each collection's, then every kind again (the user, 2026-12-19): read again for it, as the
 * nearest kept of every kind would leave out a harbour among a port's many lights
 */
class NearbyPlaces : public View {
public:
    explicit NearbyPlaces(const bool fromOrigin) : View("Nearby"), fromOrigin(fromOrigin) { }

    bool notifyCharacter(char c) override;

    void notifyTab() override;

    void notifyEnter() override;

    void notifyEsc() override;

protected:
    void enter() override;

    void released() override;

private:
    const bool fromOrigin;
    position_coords around = {};
    // The kind listed alone, or every kind
    static constexpr nearby_kind_t NEARBY_EVERY_KIND = 0xFF;
    nearby_kind_t only = NEARBY_EVERY_KIND;
    std::unique_ptr<nearby_t> nearby;   // Some 6 KB, from the heap while the page is open
    // Each collection's cells of the hash in its location index, whether its places come by it, and the lengths whose
    // run is still to read
    location_path_t path[COLLECTION_COUNT];
    bool indexed[COLLECTION_COUNT] = {};
    bool runPending[COLLECTION_COUNT][NEARBY_LEVELS] = {};
    int level = 0;          // The characters of the hash shared
    uint32_t marked = 0;
    uint32_t first = 0;     // The first in the window

    enum {
        LISTING,
        SHOWING
    } state = LISTING;

    nearby_kind_t chosenKind = NEARBY_WAYPOINT;
    waypoint_t chosen;

    uint32_t shown() const;
    bool listed(nearby_kind_t kind) const;
    int widestOfAll() const;
    void collect();
    void nextFilter();
    static const char *filter_label(nearby_kind_t kind);
    uint32_t readCollection(uint8_t number);
    uint32_t readRun(uint8_t number, int length);
    void readLevel();
    bool read(const nearby_point_t &point, waypoint_t *waypoint);
    void draw();
    void drawChosen();
    void setPlace(bool origin);
};

// The mark of a place of a kind in a list of every kind, by its description: its collection's or its icon
// (place_mark, collections.h), a space for the navigator's own
const char *nearby_mark(nearby_kind_t kind, const char *description);

#endif //NAVIPUTER_NEARBY_UI_H
