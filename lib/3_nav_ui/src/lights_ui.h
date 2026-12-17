//
// Positions > Waypoints > Lights (info/lights.md): the world's lights, a collection on the card, found by name or by
// number as the navigator's waypoints are. A light is never one of the navigator's own: chosen, it fills the origin or
// the destination, registers for chart work, which take its position, its character and its provenance and keep their
// own names; a route takes the origin or destination as a copy of its own. The map is OpenStreetMap's, under the ODbL:
// the attribution is in licenses/, where it goes on the device is still to be decided.
//

#ifndef NAVIPUTER_LIGHTS_UI_H
#define NAVIPUTER_LIGHTS_UI_H

#include <screen.h>
#include <index.h>
#include <waypoint_types.h>

/*
 * Find: the lights whose names or numbers begin with what is typed; Tab completes to where the names part, Del takes a
 * letter back. Enter shows the first: its name, its character, its position, with 1 the origin, 2 the destination.
 * A name is found by its own words, whatever its language: "Cabo de Formentor" by formentor (NaviMeris). Without the card, or with no copy of the lights to read, says so. Esc leaves
 */
class FindLight : public Page {
public:
    bool takesTyping() const override { return true; }

    FindLight() : Page("Lights") { }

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
    index_result_t found;
    waypoint_t chosen;

    void drawChoices();
    void drawChosen();
    void setPlace(bool origin);
};

#endif //NAVIPUTER_LIGHTS_UI_H
