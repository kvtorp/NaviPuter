//
// Positions > Waypoints > Charted (info/lights.md): the places of every collection on the card, the world's lights
// among them, found by name or by number as the navigator's waypoints are. A charted place is never one of the
// navigator's own: chosen, it fills the origin or the destination, registers for chart work, which take its position,
// its description and its provenance and keep their own names; a route takes the origin or destination as a copy of
// its own. The map is OpenStreetMap's, under the ODbL: the attribution is in licenses/, where it goes on the device is
// still to be decided.
//

#ifndef NAVIPUTER_LIGHTS_UI_H
#define NAVIPUTER_LIGHTS_UI_H

#include <screen.h>
#include <index.h>
#include <waypoint_types.h>
#include <file_formats_types.h>

// The most places a lookup lists: the lines under none
constexpr uint8_t CHARTED_FOUND = 6;

// A place found: its collection and its slot in it
typedef struct charted_place_t {
    uint8_t collection;
    uint32_t slot;
} charted_place_t;

/*
 * Find: the places of every collection whose names or numbers begin with what is typed, each marked by its
 * collection's mark (a light *), taken in turn from each collection that has some, so that one collection's many do
 * not hide another's; Tab completes to where the names part in every collection, Del takes a letter back. Enter shows
 * the first: its name, its description, its position, with 1 the origin, 2 the destination. A name is found by its own
 * words, whatever its language: "Cabo de Formentor" by formentor (NaviMeris). Without the card, or with no copy of any
 * collection to read, says so. Esc leaves
 */
class FindLight : public Page {
public:
    bool takesTyping() const override { return true; }

    FindLight() : Page("Charted") { }

    bool notifyCharacter(char c) override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

protected:
    void enter() override;

private:
    enum {
        CHOOSING,
        SHOWING
    } state = CHOOSING;

    lookup_seq input;
    charted_place_t found[CHARTED_FOUND];
    uint8_t foundCount = 0;
    uint8_t chosenCollection = 0;
    waypoint_t chosen;

    void lookup();
    void drawChoices();
    void drawChosen();
    void setPlace(bool origin);
};

#endif //NAVIPUTER_LIGHTS_UI_H
