//
// The route screens, Positions > Routes (info/routes.md). A route is planned as legs, each from a point to the next:
// the list of routes, a new route, a route's legs and what can be done to a leg or the route, and the current leg of
// the route followed
//

#ifndef NAVIPUTER_ROUTES_UI_H
#define NAVIPUTER_ROUTES_UI_H
#include <screen.h>
#include <routes.h>

// The most points of a route its screens show, and the most routes the list does
constexpr uint32_t ROUTE_SHOWN_POINTS = 64;
constexpr uint32_t ROUTE_SHOWN_ROUTES = 32;

// A route's points as its screens show them: each with its waypoint, found by number
typedef struct shown_point_t {
    uint32_t slot;
    uint32_t number;
    file_string name;
    position_coords position;
    bool found;
} shown_point_t;

typedef struct shown_route_t {
    route_t route;
    shown_point_t points[ROUTE_SHOWN_POINTS];
    uint32_t count;
} shown_route_t;

/*
 * A leg in full, for planning and for typing into a chartplotter: its ends by name and position, the rhumb line's
 * course and distance, and the great circle's distance and first course beside it
 */
class LegView : public View {
public:
    LegView() : View("Leg") { }

    // The leg from point n of the route shown
    void show(Page *returnTo, const shown_route_t *route, uint32_t n);

protected:
    void enter() override;

private:
    const shown_route_t *route = nullptr;
    uint32_t leg = 0;
};

// The points of a route with their positions, for typing into a chartplotter; the arrows and - and = turn the pages
class PointPositions : public View {
public:
    PointPositions() : View("Positions") { }

    void show(Page *returnTo, const shown_route_t *route);

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    const shown_route_t *route = nullptr;
    uint32_t page = 0;

    void draw();
};

/*
 * A leg split along its great circle (the user, 2026-12-24): the great circle's distance and how much longer the rhumb
 * line is, then the longest part wanted, nm, 100 on a bare Enter. The leg is cut into equal parts no longer than that,
 * the points between put in as waypoints for the route alone, each part a rhumb line to steer. No shorter than the
 * route's screens can show all of
 */
class SplitLegWizard : public ScalarWizard {
public:
    SplitLegWizard() : ScalarWizard("Split") { }

    // Set before opening: the point the leg is from, the leg's two distances, nm, and the most parts it may take
    uint32_t from = ROUTE_NONE;
    double greatCircle = 0;
    double rhumb = 0;
    uint32_t mostParts = 1;

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    const char *currentLabel() const override { return "Default"; }

    double lowest() const override;

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;
};

/*
 * A route's screen: its name and total, then its legs, each from a point to the next with the rhumb course and
 * distance; the arrows move the mark, - and = a page. Enter on the route: what can be done to it (points at the start
 * and the end, the points' positions, removing the first point, deleting the route); on a leg: what can be done to
 * it (in full, points into it, split along its great circle, follow from it, removing its end). Removing and deleting
 * are asked, 0 goes ahead. Esc: from the actions back to the legs, from the legs out
 */
class RouteView : public Page {
public:
    RouteView() : Page("Route") { }

    // Opened on the route in a slot
    void show(Page *returnTo, uint32_t routeSlot);

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    void notifyEsc() override;

    void resume() override;

protected:
    void enter() override;

    void released() override;

private:
    uint32_t routeSlot = 0;
    std::unique_ptr<shown_route_t> shown;   // Some 5 KB, from the heap while the page is open
    uint32_t marked = 0;    // 0 the route, n the leg from point n - 1
    uint32_t first = 0;     // The first leg in the window, from 0

    enum {
        ROWS,
        ROUTE_ACTIONS,
        LEG_ACTIONS,
        CHOOSING,
        REMOVING,
        DELETING,
        GONE
    } state = ROWS;

    uint32_t insertAfter = ROUTE_NONE;  // Where a waypoint chosen goes
    uint32_t removing = ROUTE_NONE;     // The point asked to be removed
    YesNoInput question;
    char questionText[MESSAGE_LENGTH] = {};
    LegView legView;
    PointPositions positions;
    SplitLegWizard splitWizard;

    uint32_t legCount() const;
    bool load();
    void draw();
    void drawRows();
    void routeAction(char c);
    void legAction(char c);
    void choose(uint32_t after);
    void askRemove(uint32_t point);
    void addPlace(bool origin, uint32_t after);
    void split(uint32_t from);
    void follow(uint32_t from);
};

// The routes, by number and name with their points; the arrows move the mark, Enter opens the marked one
class RouteList : public View {
public:
    explicit RouteList(RouteView *view) : View("List"), view(view) { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    void resume() override;

protected:
    void enter() override;

private:
    RouteView *const view;
    uint32_t slots[ROUTE_SHOWN_ROUTES] = {};
    uint32_t count = 0;
    uint32_t marked = 0;
    uint32_t first = 0;

    void draw();
};

// New: a name, then the route's screen, to add its points
class NewRoute : public WizardBase {
public:
    explicit NewRoute(RouteView *view) : WizardBase("New"), view(view) { }

    void resume() override;

protected:
    void enter() override;

private:
    RouteView *const view;
    NameInput nameInput{"Route name"};
    bool named = false;
};

/*
 * The current leg of the route followed: its ends, its rhumb course and distance. 1 the leg completed, as the
 * odometer's Travel to destination: onto the odometer, the destination the origin now, the next point the
 * destination, and after the last the route done. 2 stops following. Other keys nothing, Esc leaves
 */
class CurrentLeg : public View {
public:
    CurrentLeg() : View("Current leg") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;
};

#endif //NAVIPUTER_ROUTES_UI_H
