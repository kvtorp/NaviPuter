//
// The waypoint screens, Positions > Waypoints (info/waypoints.md): finding one by typing its name or number, and using
// it as origin or destination, or deleting it; adding one typed in, or the fix, or the origin. And in Positions >
// Origin and > Destination: setting either from a waypoint found, or from the last fix
//

#ifndef NAVIPUTER_WAYPOINTS_UI_H
#define NAVIPUTER_WAYPOINTS_UI_H

#include <screen.h>
#include <index.h>
#include <waypoint_types.h>

/*
 * Find: the waypoints whose names or numbers begin with what is typed, as the body chooser shows bodies; Tab completes
 * to where the names part, Del takes a letter back. Enter shows the first, when something is typed: its number, name
 * and position, with 1 use it as origin, 2 as destination, 3 delete it, after the question, which 0 answers. Other
 * keys do nothing; Esc leaves.
 * Found for the origin or the destination, Enter sets the first as that at once, and the message shows which. Found
 * for another screen, Enter takes the first back to it, as chosen()
 */
enum find_use_t {
    FIND_ANY,
    FIND_ORIGIN,
    FIND_DESTINATION,
    FIND_CHOOSE
};

class FindWaypoint : public Page {
public:
    bool takesTyping() const override { return true; }

    explicit FindWaypoint(const char *n = "Find", const find_use_t use = FIND_ANY) : Page(n), use(use) { }

    bool notifyCharacter(char c) override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

    // Found for another screen: whether one was taken, and which
    bool set = false;

    const waypoint_t &choice() const {
        return chosen;
    }

protected:
    void enter() override;

private:
    const find_use_t use;

    enum {
        CHOOSING,
        SHOWING,
        CONFIRMING
    } state = CHOOSING;

    lookup_seq input;
    index_result_t found;
    waypoint_t chosen;

    void drawChoices();
    void drawChosen();
    void act(char c);
    void setPlace(bool origin);
};

// From last fix: the origin or the destination set to the FIX waypoint; with no fix, says so
class PlaceFromFix : public View {
public:
    PlaceFromFix(const char *n, const bool origin) : View(n), origin(origin) { }

protected:
    void enter() override;

private:
    const bool origin;
};

// New: a name, then a latitude and a longitude, kept as a waypoint typed in
class NewWaypoint : public WizardBase {
public:
    NewWaypoint() : WizardBase("New") { }

    void resume() override;

protected:
    void enter() override;

private:
    NameInput nameInput{"Waypoint name"};
    CoordinateInput latitudeInput{"Latitude", 'N', 'S'};
    CoordinateInput longitudeInput{"Longitude", 'E', 'W'};

    enum {
        NAME,
        LATITUDE,
        LONGITUDE
    } state = NAME;
};

/*
 * Save the fix, Save the origin: a name for the position of the last fix, or of the origin, kept as a waypoint. With
 * no fix, or no origin, says so
 */
class SavePositionWaypoint : public WizardBase {
public:
    // fromFix: the last fix, FIX; else the origin
    SavePositionWaypoint(const char *n, const bool fromFix) : WizardBase(n), fromFix(fromFix) { }

    void resume() override;

protected:
    void enter() override;

private:
    const bool fromFix;
    position_coords position = {};
    bool calculated = false;
    NameInput nameInput{"Waypoint name"};
};

// Device > Maintenance > Waypoints: the counts of waypoints and of deleted slots, and compacting the file, which 0 does
class CompactWaypoints : public GuardedAction {
public:
    CompactWaypoints() : GuardedAction("Compact waypoints") { }

protected:
    bool ask(char *text, size_t size) override;

    const char *verb() const override { return "Compact"; }

    void act() override;
};

#endif //NAVIPUTER_WAYPOINTS_UI_H
