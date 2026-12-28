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

// What is typed as the indexes look it up: its letters and digits, each as an index's edge
lookup_seq charted_sequence(const file_string &typed);

// The places of every collection with an index whose names or numbers begin with input, taken in turn from each, the
// first of each first, at most CHARTED_FOUND; the number found (Find, and the web view's /api/charted)
uint8_t charted_lookup(const lookup_seq &input, charted_place_t *found);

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

/*
 * The groups of flashes seen, as the charts write them: 4, or 3+1; Enter on nothing for one flash at a time
 */
class GroupInput : public InputBase {
public:
    bool takesTyping() const override { return true; }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    // Set before opening: lines above the question
    const char *context = "";

    uint8_t groups[4] = {};
    uint8_t groupCount = 0;

protected:
    void printQuestion() override;

private:
    bool invalid = false;
};

/*
 * The period seen, seconds: typed, or timed with Tab pressed at the start of each group seen, the device counting the
 * time between (the user, 2026-12-24: "maybe even build in a stopwatch"), the mean of every interval taken, so that
 * several periods timed come out better than one. Enter takes what is typed, else what was timed; on nothing, the
 * period is not known, and not held against any light
 */
class PeriodInput : public InputBase {
public:
    bool takesTyping() const override { return true; }

    bool notifyCharacter(char c) override;

    void notifyTab() override;

    void notifyEnter() override;

    const char *context = "";

    float period = 0;           // Seconds; 0 not known

protected:
    void enter() override;

    void printQuestion() override;

private:
    unsigned long firstMark = 0;
    unsigned long lastMark = 0;
    uint32_t marks = 0;
    bool invalid = false;

    float timed() const;
};

// A light that may be the one seen: where it is kept, how well it matches, and how far it is
typedef struct light_candidate_t {
    uint8_t collection;
    uint32_t slot;
    uint8_t match;              // light_match_t
    float distance;             // nm, from the origin
} light_candidate_t;

constexpr uint8_t LIGHT_CANDIDATES = 24;

/*
 * The lights that may be the one seen, the matches first, then the near misses, each the nearest first: = a match, ~ a
 * near miss, with the distance from the origin. The arrows move the mark, Enter shows the one marked: its name, its
 * character, its position, and its bearing and distance from the origin; Esc back to the list, and out
 */
class LightCandidates : public View {
public:
    LightCandidates() : View("Lights seen") { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    void notifyEsc() override;

    light_candidate_t candidates[LIGHT_CANDIDATES] = {};
    uint8_t count = 0;
    position_coords around = {};
    uint32_t looked = 0;        // The lights looked at

protected:
    void enter() override;

private:
    uint8_t marked = 0;
    uint8_t first = 0;
    bool showing = false;

    void draw();
    void drawShown();
};

/*
 * Positions > Waypoints > Light seen (info/lights.md, "Identify a light by its character"): what is seen, the kind of
 * light, its groups of flashes, its colour and its period, typed or timed; then the lights within reach of the origin,
 * the dead reckoning, that show it, and the near misses beside them: the same flashes grouped otherwise, or the period
 * a little off. A light is within reach within its range where its description gives one, else 30 nm. Esc at any
 * step leaves
 */
class IdentifyLight : public WizardBase {
public:
    IdentifyLight() : WizardBase("Light seen") { }

    void resume() override;

protected:
    void enter() override;

private:
    enum {
        KIND_ASKED,
        GROUPS_ASKED,
        COLOUR_ASKED,
        PERIOD_ASKED,
        SHOWN
    } state = KIND_ASKED;

    ChoiceInput kindInput;
    GroupInput groupInput;
    ChoiceInput colourInput;
    PeriodInput periodInput;
    LightCandidates results;

    uint8_t kind = 0;               // light_kind_t
    uint8_t colours = 0;
    char seenText[64] = {};

    void askColour();
    void askPeriod();
    void search();
    void describeSeen();
};

#endif //NAVIPUTER_LIGHTS_UI_H
