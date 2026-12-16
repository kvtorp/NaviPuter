//
// The route screens, Positions > Routes (info/routes.md): the list of routes, a new route, a route's points with their
// legs and what can be done at a point, and the next leg of the route followed
//

#ifndef NAVIPUTER_ROUTES_UI_H
#define NAVIPUTER_ROUTES_UI_H
#include <screen.h>
#include <routes.h>

// The most points of a route a route's screen shows, and the most routes the list does
constexpr uint32_t ROUTE_SHOWN_POINTS = 64;
constexpr uint32_t ROUTE_SHOWN_ROUTES = 32;

/*
 * A route's screen: its total, then its points, a mark on one, each with the rhumb course and distance of the leg to
 * the next; the arrows move the mark, - and = a page. Enter: what can be done at the marked point, each by its digit:
 * a waypoint, the origin or the destination added after it, the route followed from it, the point removed, a waypoint
 * added first, the route deleted. Removing and deleting are asked, 0 goes ahead. Esc: from the actions back to the
 * points, from the points out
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

private:
    typedef struct shown_point_t {
        uint32_t slot;
        uint32_t number;
        file_string name;
        position_coords position;
        bool found;
    } shown_point_t;

    uint32_t routeSlot = 0;
    route_t route;
    shown_point_t points[ROUTE_SHOWN_POINTS] = {};
    uint32_t count = 0;
    uint32_t marked = 0;
    uint32_t first = 0;

    enum {
        POINTS,
        ACTIONS,
        CHOOSING_AFTER,
        CHOOSING_FIRST,
        REMOVING,
        DELETING,
        GONE
    } state = POINTS;

    YesNoInput question;
    char questionText[MESSAGE_LENGTH] = {};

    bool load();
    void draw();
    void drawPoints();
    void drawActions();
    void act(char c);
    uint32_t markedSlot() const;
    void addPlace(bool origin);
    void follow();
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
 * Next leg: the leg of the route followed travelled, as the odometer's Travel to destination: onto the odometer, the
 * destination the origin now, the next point the destination; after the last, the route done
 */
class NextRouteLeg : public View {
public:
    NextRouteLeg() : View("Next leg") { }

protected:
    void enter() override;
};

#endif //NAVIPUTER_ROUTES_UI_H
