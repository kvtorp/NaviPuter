#include "routes_ui.h"
#include "waypoints_ui.h"
#include <route_book.h>
#include <waypoint_library.h>
#include <places.h>
#include <geodesy.h>
#include <string.h>

// The waypoint to add, found as in Positions > Waypoints > Find, Enter taking the first
static FindWaypoint routeWaypointFinder("Waypoint", FIND_CHOOSE);

// The points on a route's screen, under its title line and over the line of keys
static constexpr uint32_t ROUTE_WINDOW = 5;

// The routes on the list, under its title line
static constexpr uint32_t ROUTE_LIST_WINDOW = 6;

// The mark moved by the arrows, and - and = a page; the window follows it. Whether the key was one of them
static bool move_mark(const char c, uint32_t *marked, uint32_t *first, const uint32_t window, const uint32_t count) {
    const int32_t step = arrow_step(c) + page_step(c) * (int32_t) window;

    if (step == 0 || count == 0) {
        return false;
    }

    const int64_t moved = (int64_t) *marked + step;
    *marked = moved < 0 ? 0 : moved >= count ? count - 1 : (uint32_t) moved;
    *first = *marked < *first ? *marked : *marked >= *first + window ? *marked + 1 - window : *first;
    return true;
}


// ************** A route

void RouteView::show(Page *returnTo, const uint32_t slot) {
    routeSlot = slot;
    open(returnTo);
}

void RouteView::enter() {
    marked = 0;
    first = 0;
    state = POINTS;
    draw();
}

// The route and its points, their waypoints found by number, from the file; false if the route is not there
bool RouteView::load() {
    route_point_t point;
    waypoint_t waypoint;
    count = 0;

    const bool found = routeBook.route(routeSlot, &route);

    if (!found) {
        return false;
    }

    for (uint32_t at = route.first; at != ROUTE_NONE && count < ROUTE_SHOWN_POINTS && routeBook.point(at, &point);
         at = point.next) {
        shown_point_t &shown = points[count++];
        shown.slot = at;
        shown.number = point.waypoint;
        shown.found = routeBook.pointWaypoint(point, &waypoint);
        shown.name = shown.found ? waypoint.name : file_string{};
        shown.position = shown.found ? waypoint.position : position_coords{};
    }

    if (count < route.count) {
        LOG_ERROR("ER1616", "Routes: R%lu has %lu points, %lu shown", (unsigned long) route.number,
                  (unsigned long) route.count, (unsigned long) count);
    }

    marked = count == 0 ? 0 : marked >= count ? count - 1 : marked;
    first = marked < first ? marked : first;
    return true;
}

void RouteView::draw() {
    const bool loaded = load();

    if (!loaded) {
        state = GONE;
        screen.message.show(parent, "The route is\nnot there");
        return;
    }

    screen.clearScreen();

    if (state == ACTIONS) {
        drawActions();
    } else {
        drawPoints();
    }

    screen.update();
}

void RouteView::drawPoints() {
    double total = 0;
    double courses[ROUTE_WINDOW] = {};
    double distances[ROUTE_WINDOW] = {};

    // The legs: each from a point to the next, along the rhumb line
    for (uint32_t n = 0; n + 1 < count; n++) {
        double course = 0;
        double distance = 0;
        loxodrome_course_distance(points[n].position, points[n + 1].position, &course, &distance);
        total += distance;

        if (n >= first && n < first + ROUTE_WINDOW) {
            courses[n - first] = course;
            distances[n - first] = distance;
        }
    }

    screen.printf("R%lu %.12s %.1f nm\n", (unsigned long) route.number, route.name.buffer, total);

    if (count == 0) {
        screen.println("No points yet");
        screen.println("Enter: add one");
        return;
    }

    for (uint32_t n = first; n < first + ROUTE_WINDOW && n < count; n++) {
        // A waypoint not there by its number, as the route names it
        char name[20];
        const bool missing = !points[n].found;

        if (missing) {
            snprintf(name, sizeof(name), "WP%lu?", (unsigned long) points[n].number);
        } else {
            snprintf(name, sizeof(name), "%.12s", points[n].name.buffer);
        }

        const char *mark = n == marked ? "▶" : " ";
        const bool legShown = n + 1 < count && !missing && points[n + 1].found;

        if (legShown) {
            screen.printf("%s%-12s %03.0f %5.1f\n", mark, name, normalise_course(courses[n - first]),
                          distances[n - first]);
        } else {
            screen.printf("%s%s\n", mark, name);
        }
    }

    // The window's lines filled, so that the keys stay at the bottom
    for (uint32_t n = count - first; n < ROUTE_WINDOW; n++) {
        screen.println();
    }

    screen.print(route.active ? "Followed. Enter: act" : "Enter: act on the point");
}

void RouteView::drawActions() {
    screen.println("1: Waypoint after");
    screen.println("2: Origin after");
    screen.println("3: Destination after");
    screen.println("4: Follow from here");
    screen.println("5: Remove the point");
    screen.println("6: Waypoint first");
    screen.print("7: Delete the route");
}

// The slot of the marked point; ROUTE_NONE with none, so that a point is added first
uint32_t RouteView::markedSlot() const {
    return count == 0 ? ROUTE_NONE : points[marked].slot;
}

bool RouteView::notifyCharacter(const char c) {
    if (state == ACTIONS) {
        act(c);
        return false;
    }

    if (state == POINTS && move_mark(c, &marked, &first, ROUTE_WINDOW, count)) {
        draw();
    }

    return false;
}

void RouteView::notifyEnter() {
    if (state == POINTS) {
        state = ACTIONS;
        draw();
    }
}

void RouteView::notifyEsc() {
    if (state == ACTIONS) {
        state = POINTS;
        draw();
        return;
    }

    leave();
}

// A digit of the actions; any other key nothing
void RouteView::act(const char c) {
    const bool pointThere = count > 0;

    switch (c) {
        case '1':
            state = CHOOSING_AFTER;
            routeWaypointFinder.open(this);
            return;
        case '2':
        case '3':
            addPlace(c == '2');
            return;
        case '4':
            follow();
            return;
        case '5':
            if (!pointThere) {
                state = POINTS;
                screen.message.show(this, "No point to remove");
                return;
            }

            state = REMOVING;
            snprintf(questionText, sizeof(questionText), "Remove from %.12s\n%.16s?", route.name.buffer,
                     points[marked].found ? points[marked].name.buffer : "the point");
            question.question = questionText;
            question.keepLabel = "Keep";
            question.goLabel = "Remove";
            question.open(this);
            return;
        case '6':
            state = CHOOSING_FIRST;
            routeWaypointFinder.open(this);
            return;
        case '7':
            state = DELETING;
            snprintf(questionText, sizeof(questionText), "Delete route\n%.16s,\n%lu points?\nIts own waypoints go",
                     route.name.buffer, (unsigned long) count);
            question.question = questionText;
            question.keepLabel = "Keep";
            question.goLabel = "Delete";
            question.open(this);
            return;
        default:
            return;
    }
}

void RouteView::addPlace(const bool origin) {
    route_point_t point;
    const position_p place = origin ? places.origin() : places.destination();
    state = POINTS;

    if (place.provenance == NOT_SET) {
        screen.message.show(this, origin ? "No origin set" : "No destination set");
        return;
    }

    const bool added = routeBook.addPlace(routeSlot, markedSlot(), origin, &point);
    marked = added && count > 0 ? marked + 1 : marked;
    screen.message.show(this, added ? (origin ? "Origin added,\na copy for the route" :
                                       "Destination added,\na copy for the route")
                                    : "NOT added");
}

void RouteView::follow() {
    char text[MESSAGE_LENGTH];
    state = POINTS;

    if (count < 2 || marked + 1 >= count) {
        screen.message.show(this, "No leg from here:\nthe last point");
        return;
    }

    const route_leg_t leg = routeBook.follow(routeSlot, markedSlot());

    if (!leg.started) {
        screen.message.show(this, leg.waypointMissing ? "A waypoint of the\nleg is not there" : "NOT followed");
        return;
    }

    snprintf(text, sizeof(text), "Following %.12s\nOrigin %.16s\nDestination\n%.16s%s", route.name.buffer,
             leg.from.name.buffer, leg.to.name.buffer, leg.saved ? "" : "\nNOT saved");
    screen.message.show(parent, text);
}

// Back from the finder, a question, or a message
void RouteView::resume() {
    const bool choosing = state == CHOOSING_AFTER || state == CHOOSING_FIRST;

    if (choosing && routeWaypointFinder.set) {
        route_point_t point;
        const uint32_t after = state == CHOOSING_FIRST ? ROUTE_NONE : markedSlot();
        const bool added = routeBook.addWaypoint(routeSlot, after, routeWaypointFinder.choice().number, &point);
        marked = state == CHOOSING_FIRST || count == 0 ? 0 : marked + 1;
        state = POINTS;
        screen.message.show(this, added ? "Waypoint added" : "NOT added");
        return;
    }

    if (state == REMOVING && question.set && question.goAhead) {
        const bool removed = routeBook.removePoint(points[marked].slot);
        state = POINTS;
        screen.message.show(this, removed ? "Point removed" : "NOT removed");
        return;
    }

    if (state == DELETING && question.set && question.goAhead) {
        const bool deleted = routeBook.removeRoute(routeSlot);
        state = GONE;
        screen.message.show(parent, deleted ? "Route deleted" : "Route NOT deleted");
        return;
    }

    if (state == GONE) {
        leave();
        return;
    }

    state = POINTS;
    draw();
}


// ************** The list

void RouteList::enter() {
    marked = 0;
    first = 0;
    draw();
}

void RouteList::resume() {
    draw();
}

void RouteList::draw() {
    route_t route;
    count = 0;

    for (uint32_t slot = 0; count < ROUTE_SHOWN_ROUTES && routeBook.findRoute(slot, &route); slot = route.slot + 1) {
        slots[count++] = route.slot;
    }

    marked = count == 0 ? 0 : marked >= count ? count - 1 : marked;
    first = marked < first ? marked : first;

    screen.clearScreen();

    if (count == 0) {
        screen.println("No routes");
        screen.println("New makes one");
        screen.update();
        return;
    }

    screen.printf("%lu route%s\n", (unsigned long) count, count == 1 ? "" : "s");

    for (uint32_t n = first; n < first + ROUTE_LIST_WINDOW && n < count; n++) {
        const bool read = routeBook.route(slots[n], &route);
        const char *mark = n == marked ? "▶" : " ";

        if (read) {
            screen.printf("%sR%lu %-12.12s %lu%s\n", mark, (unsigned long) route.number, route.name.buffer,
                          (unsigned long) route.count, route.active ? " F" : "");
        } else {
            screen.printf("%s? not readable\n", mark);
        }
    }

    screen.update();
}

bool RouteList::notifyCharacter(const char c) {
    if (move_mark(c, &marked, &first, ROUTE_LIST_WINDOW, count)) {
        draw();
    }

    return false;
}

void RouteList::notifyEnter() {
    if (count > 0) {
        view->show(this, slots[marked]);
    }
}


// ************** New

void NewRoute::enter() {
    named = false;
    nameInput.open(this);
}

void NewRoute::resume() {
    // Back from the route's screen, or the name not given
    if (named || !nameInput.set) {
        leave();
        return;
    }

    route_t route;
    const bool made = routeBook.newRoute(nameInput.name, &route);
    named = true;

    if (!made) {
        screen.message.show(this, "Route NOT saved");
        return;
    }

    view->show(this, route.slot);
}


// ************** Next leg

void NextRouteLeg::enter() {
    char text[MESSAGE_LENGTH];
    const route_leg_t leg = routeBook.nextLeg();

    if (!leg.travel.travelled && !leg.travel.originMissing && !leg.travel.destinationMissing) {
        screen.message.show(parent, "No route followed\nRoutes > List, a\npoint, Enter, 4");
        return;
    }

    if (!leg.travel.travelled) {
        snprintf(text, sizeof(text), "Nothing travelled%s%s", leg.travel.originMissing ? "\nNo origin set" : "",
                 leg.travel.destinationMissing ? "\nNo destination set" : "");
        screen.message.show(parent, text);
        return;
    }

    if (leg.finished) {
        snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\nRoute done: the\nlast point the origin%s",
                 leg.travel.leg, leg.travel.odometer, leg.saved ? "" : "\nNOT saved");
        screen.message.show(parent, text);
        return;
    }

    if (!leg.started) {
        snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\nThe next point's\nwaypoint is not there",
                 leg.travel.leg, leg.travel.odometer);
        screen.message.show(parent, text);
        return;
    }

    snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\nNow to %.16s%s", leg.travel.leg, leg.travel.odometer,
             leg.to.name.buffer, leg.saved ? "" : "\nNOT saved");
    screen.message.show(parent, text, leg.to.position);
}
