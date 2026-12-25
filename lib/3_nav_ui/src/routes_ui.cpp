#include "routes_ui.h"
#include "waypoints_ui.h"
#include <route_book.h>
#include <waypoint_library.h>
#include <places.h>
#include <geodesy.h>
#include <angles.h>
#include <headings.h>
#include <logging.h>
#include <string.h>
#include <math.h>

// The waypoint to add, found as in Positions > Waypoints > Find, Enter taking the first
static FindWaypoint routeWaypointFinder("Waypoint", FIND_CHOOSE);

// The legs on a route's screen, two lines each, under its title line
static constexpr uint32_t LEG_WINDOW = 3;

// The routes on the list, under its title line
static constexpr uint32_t ROUTE_LIST_WINDOW = 6;

// The points on a page of positions, two lines each, under its title line
static constexpr uint32_t POSITIONS_PER_PAGE = 3;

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

// The route in a slot and its points, their waypoints found by number; false if the route is not there
static bool load_route(const uint32_t slot, shown_route_t *shown) {
    route_point_t point;
    waypoint_t waypoint;
    shown->count = 0;

    const bool found = routeBook.route(slot, &shown->route);

    if (!found) {
        return false;
    }

    for (uint32_t at = shown->route.first; at != ROUTE_NONE && shown->count < ROUTE_SHOWN_POINTS &&
                                           routeBook.point(at, &point); at = point.next) {
        shown_point_t &one = shown->points[shown->count++];
        one.slot = at;
        one.number = point.waypoint;
        one.found = routeBook.pointWaypoint(point, &waypoint);
        one.name = one.found ? waypoint.name : file_string{};
        one.position = one.found ? waypoint.position : position_coords{};
    }

    if (shown->count < shown->route.count) {
        LOG_ERROR("ER1616", "Routes: R%lu has %lu points, %lu shown", (unsigned long) shown->route.number,
                  (unsigned long) shown->route.count, (unsigned long) shown->count);
    }

    return true;
}

// A point's name, or its number with a question mark where its waypoint is not there
static void point_name(char *text, const size_t size, const shown_point_t &point) {
    if (point.found) {
        snprintf(text, size, "%s", point.name.buffer);
    } else {
        snprintf(text, size, "WP%lu?", (unsigned long) point.number);
    }
}

// The rhumb course and distance of the leg from point n; false if either end's waypoint is not there
static bool leg_rhumb(const shown_route_t &shown, const uint32_t n, double *course, double *distance) {
    const bool ends = n + 1 < shown.count && shown.points[n].found && shown.points[n + 1].found;

    if (ends) {
        loxodrome_course_distance(shown.points[n].position, shown.points[n + 1].position, course, distance);
    }

    return ends;
}


// ************** A leg in full

void LegView::show(Page *returnTo, const shown_route_t *shown, const uint32_t n) {
    route = shown;
    leg = n;
    open(returnTo);
}

void LegView::enter() {
    const shown_point_t &from = route->points[leg];
    const shown_point_t &to = route->points[leg + 1];
    char name[24];
    char position[32];

    screen.clearScreen();
    point_name(name, sizeof(name), from);
    screen.printf("Leg %lu: %.16s\n", (unsigned long) leg + 1, name);
    format_position_line(position, sizeof(position), from.position);
    screen.println(from.found ? position : "not there");
    point_name(name, sizeof(name), to);
    screen.printf("to %.20s\n", name);
    format_position_line(position, sizeof(position), to.position);
    screen.println(to.found ? position : "not there");

    double course = 0;
    double distance = 0;
    const bool ends = leg_rhumb(*route, leg, &course, &distance);

    if (!ends) {
        screen.update();
        return;
    }

    char bearing[24];
    format_heading(bearing, sizeof(bearing), course, from.position);
    screen.printf("Rhumb %s %.1f nm\n", bearing, distance);

    const geodesic_t geodesic = geodesic_inverse(from.position, to.position);
    format_heading(bearing, sizeof(bearing), geodesic.initialCourse, from.position);
    screen.printf("Great circle %.1f nm\n", geodesic.distance);
    screen.printf("starting on %s", bearing);
    screen.update();
}


// ************** The points' positions

void PointPositions::show(Page *returnTo, const shown_route_t *shown) {
    route = shown;
    open(returnTo);
}

void PointPositions::enter() {
    page = 0;
    draw();
}

bool PointPositions::notifyCharacter(const char c) {
    const uint32_t pages = (route->count + POSITIONS_PER_PAGE - 1) / POSITIONS_PER_PAGE;

    if (turn_page(c, &page, pages)) {
        draw();
    }

    return false;
}

void PointPositions::draw() {
    const uint32_t from = page * POSITIONS_PER_PAGE;
    const uint32_t to = from + POSITIONS_PER_PAGE < route->count ? from + POSITIONS_PER_PAGE : route->count;

    screen.clearScreen();
    screen.printf("%.12s, points %lu-%lu\n", route->route.name.buffer, (unsigned long) from + 1, (unsigned long) to);

    for (uint32_t n = from; n < to; n++) {
        char name[24];
        char position[32];
        point_name(name, sizeof(name), route->points[n]);
        format_position_line(position, sizeof(position), route->points[n].position);
        screen.printf("%lu %.20s\n%s\n", (unsigned long) n + 1, name, route->points[n].found ? position : "");
    }

    screen.update();
}


// ************** A route

void RouteView::show(Page *returnTo, const uint32_t slot) {
    routeSlot = slot;
    open(returnTo);
}

void RouteView::enter() {
    marked = 0;
    first = 0;
    state = ROWS;
    draw();
}

uint32_t RouteView::legCount() const {
    return shown == nullptr || shown->count < 2 ? 0 : shown->count - 1;
}

bool RouteView::load() {
    if (!hold_page_memory(shown, name)) {
        return false;
    }

    const bool loaded = load_route(routeSlot, shown.get());

    marked = marked > legCount() ? legCount() : marked;
    first = marked > 0 && marked - 1 < first ? marked - 1 : first;
    return loaded;
}

void RouteView::draw() {
    const bool loaded = load();

    if (!loaded) {
        state = GONE;
        screen.message.show(parent, "The route is\nnot there");
        return;
    }

    screen.clearScreen();

    switch (state) {
        case ROUTE_ACTIONS:
            screen.println("1: Waypoint at start");
            screen.println("2: Waypoint at end");
            screen.println("3: Origin at start");
            screen.println("Q: Destination at end");
            screen.println("W: Points' positions");
            screen.println("E: Remove first point");
            screen.print("A: Delete the route");
            break;
        case LEG_ACTIONS:
            screen.println("1: The leg in full");
            screen.println("2: Waypoint into it");
            screen.println("3: Origin into it");
            screen.println("Q: Destination into it");
            screen.println("W: Split, great circle");
            screen.println("E: Follow from here");
            screen.print("A: Remove its end");
            break;
        default:
            drawRows();
            break;
    }

    screen.update();
}

// The route's line, then its legs; with none, its points and how to add some
void RouteView::drawRows() {
    double total = 0;

    for (uint32_t n = 0; n < legCount(); n++) {
        double course = 0;
        double distance = 0;
        total += leg_rhumb(*shown, n, &course, &distance) ? distance : 0;
    }

    screen.printf("%sR%lu %.12s %.1f nm\n", marked == 0 ? "▶" : " ", (unsigned long) shown->route.number,
                  shown->route.name.buffer, total);

    if (legCount() == 0) {
        char name[24];

        for (uint32_t n = 0; n < shown->count; n++) {
            point_name(name, sizeof(name), shown->points[n]);
            screen.printf(" %.20s\n", name);
        }

        screen.println(shown->count == 0 ? "No points yet" : "One point, no leg yet");
        screen.print("Enter: add points");
        return;
    }

    for (uint32_t n = first; n < first + LEG_WINDOW && n < legCount(); n++) {
        char from[24];
        char to[24];
        point_name(from, sizeof(from), shown->points[n]);
        point_name(to, sizeof(to), shown->points[n + 1]);
        screen.printf("%s%.10s - %.10s\n", marked == n + 1 ? "▶" : " ", from, to);

        double course = 0;
        double distance = 0;
        const bool ends = leg_rhumb(*shown, n, &course, &distance);
        const bool current = shown->route.active && shown->route.heading == shown->points[n + 1].slot;
        char bearing[24];
        format_heading(bearing, sizeof(bearing), course, shown->points[n].position);

        if (ends) {
            screen.printf("  %s %.1f nm%s\n", bearing, distance, current ? " now" : "");
        } else {
            screen.printf("  a waypoint missing\n");
        }
    }
}

bool RouteView::notifyCharacter(const char c) {
    if (state == ROUTE_ACTIONS) {
        routeAction(c);
        return false;
    }

    if (state == LEG_ACTIONS) {
        legAction(c);
        return false;
    }

    // The mark over the route's line and the legs: the arrows a row, - and = a window of legs
    const int32_t step = arrow_step(c) + page_step(c) * (int32_t) LEG_WINDOW;

    if (state != ROWS || step == 0) {
        return false;
    }

    const int64_t row = (int64_t) marked + step;
    marked = row < 0 ? 0 : row > legCount() ? legCount() : (uint32_t) row;

    // The route's line is always shown; the window of legs follows the mark
    if (marked > 0 && marked - 1 < first) {
        first = marked - 1;
    }

    if (marked > 0 && marked - 1 >= first + LEG_WINDOW) {
        first = marked - LEG_WINDOW;
    }

    draw();
    return false;
}

void RouteView::notifyEnter() {
    if (state == ROWS) {
        state = marked == 0 ? ROUTE_ACTIONS : LEG_ACTIONS;
        draw();
    }
}

void RouteView::notifyEsc() {
    if (state == ROUTE_ACTIONS || state == LEG_ACTIONS) {
        state = ROWS;
        draw();
        return;
    }

    leave();
}

// The finder opened, for a waypoint to go after the point in slot after, or first with ROUTE_NONE
void RouteView::choose(const uint32_t after) {
    insertAfter = after;
    state = CHOOSING;
    routeWaypointFinder.open(this);
}

void RouteView::askRemove(const uint32_t point) {
    char name[24] = "the point";

    for (uint32_t n = 0; n < shown->count; n++) {
        if (shown->points[n].slot == point) {
            point_name(name, sizeof(name), shown->points[n]);
        }
    }

    removing = point;
    state = REMOVING;
    snprintf(questionText, sizeof(questionText), "Remove from %.12s\n%.20s?", shown->route.name.buffer, name);
    question.question = questionText;
    question.keepLabel = "Keep";
    question.goLabel = "Remove";
    question.open(this);
}

// A choice key of the route's actions; any other key nothing
void RouteView::routeAction(const char c) {
    const uint32_t last = shown->count == 0 ? ROUTE_NONE : shown->points[shown->count - 1].slot;

    switch (choice_index(c)) {
        case 0:
            choose(ROUTE_NONE);
            return;
        case 1:
            choose(last);
            return;
        case 2:
            addPlace(true, ROUTE_NONE);
            return;
        case 3:
            addPlace(false, last);
            return;
        case 4:
            state = ROWS;
            positions.show(this, shown.get());
            return;
        case 5:
            if (shown->count == 0) {
                state = ROWS;
                screen.message.show(this, "No point to remove");
                return;
            }

            askRemove(shown->points[0].slot);
            return;
        case 6:
            state = DELETING;
            snprintf(questionText, sizeof(questionText), "Delete route\n%.16s,\n%lu points?\nIts own waypoints go",
                     shown->route.name.buffer, (unsigned long) shown->count);
            question.question = questionText;
            question.keepLabel = "Keep";
            question.goLabel = "Delete";
            question.open(this);
            return;
        default:
            return;
    }
}

// A choice key of the marked leg's actions, the leg from point marked - 1 to point marked; any other key nothing
void RouteView::legAction(const char c) {
    const uint32_t from = marked - 1;

    switch (choice_index(c)) {
        case 0:
            state = ROWS;
            legView.show(this, shown.get(), from);
            return;
        case 1:
            choose(shown->points[from].slot);
            return;
        case 2:
        case 3:
            addPlace(choice_index(c) == 2, shown->points[from].slot);
            return;
        case 4:
            split(from);
            return;
        case 5:
            follow(from);
            return;
        case 6:
            askRemove(shown->points[marked].slot);
            return;
        default:
            return;
    }
}

void RouteView::addPlace(const bool origin, const uint32_t after) {
    route_point_t point;
    const position_p place = origin ? places.origin() : places.destination();
    state = ROWS;

    if (place.provenance == NOT_SET) {
        screen.message.show(this, origin ? "No origin set" : "No destination set");
        return;
    }

    const bool added = routeBook.addPlace(routeSlot, after, origin, &point);
    screen.message.show(this, added ? (origin ? "Origin added,\na copy for the route" :
                                       "Destination added,\na copy for the route")
                                    : "NOT added");
}

// The leg's two ways for the wizard, and the most parts the route's screens leave room for
void RouteView::split(const uint32_t from) {
    leg_ways_t ways;
    state = ROWS;

    const bool known = routeBook.legWays(shown->points[from].slot, &ways);

    if (!known) {
        screen.message.show(this, "A waypoint of the\nleg is not there:\nNOT split");
        return;
    }

    const uint32_t room = ROUTE_SHOWN_POINTS > shown->count ? ROUTE_SHOWN_POINTS - shown->count : 0;
    splitWizard.from = shown->points[from].slot;
    splitWizard.greatCircle = ways.greatCircle.distance;
    splitWizard.rhumb = ways.rhumbDistance;
    splitWizard.mostParts = room + 1 < GREAT_CIRCLE_MOST_PARTS ? room + 1 : GREAT_CIRCLE_MOST_PARTS;
    splitWizard.open(this);
}


// ************** Splitting a leg

void SplitLegWizard::printQuestion() {
    const double longer = rhumb - greatCircle;

    screen.printf("Great circle %.0f nm\n", greatCircle);

    if (longer < 0.5) {
        screen.printf("Rhumb %.0f, no longer\n", rhumb);
    } else {
        screen.printf("Rhumb %.0f, %.0f more\n", rhumb, longer);
    }

    screen.println("Longest part, nm");
}

bool SplitLegWizard::current(double *value) const {
    *value = GREAT_CIRCLE_DEFAULT_PART_NM;
    return true;
}

// Parts no shorter than the route's screens can show all of, nor than a sensible leg
double SplitLegWizard::lowest() const {
    const double fewest = ceil(greatCircle / (mostParts > 0 ? mostParts : 1));
    return fewest > GREAT_CIRCLE_SHORTEST_PART_NM ? fewest : GREAT_CIRCLE_SHORTEST_PART_NM;
}

void SplitLegWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.0f nm", value);
}

void SplitLegWizard::done() {
    char text[MESSAGE_LENGTH];
    uint32_t parts = 0;

    const bool split = routeBook.splitLeg(from, input, &parts);

    if (!split) {
        screen.message.show(parent, parts > 1 ? "Split part way:\nsee the legs" : "NOT split");
        return;
    }

    if (parts == 1) {
        snprintf(text, sizeof(text), "Not over %.0f nm:\nkept as one leg", input);
        screen.message.show(parent, text);
        return;
    }

    LOG_STATUS("Leg split along the great circle into %lu parts of %.1f nm", (unsigned long) parts,
               greatCircle / parts);
    snprintf(text, sizeof(text), "Split along the\ngreat circle into\n%lu legs of %.0f nm,\n%lu points added",
             (unsigned long) parts, greatCircle / parts, (unsigned long) parts - 1);
    screen.message.show(parent, text);
}

void RouteView::follow(const uint32_t from) {
    char text[MESSAGE_LENGTH];
    state = ROWS;

    const route_leg_t leg = routeBook.follow(routeSlot, shown->points[from].slot);

    if (!leg.started) {
        screen.message.show(this, leg.waypointMissing ? "A waypoint of the\nleg is not there" : "NOT followed");
        return;
    }

    snprintf(text, sizeof(text), "Following %.12s\nOrigin %.16s\nDestination\n%.16s%s", shown->route.name.buffer,
             leg.from.name.buffer, leg.to.name.buffer, leg.saved ? "" : "\nNOT saved");
    screen.message.show(this, text);
}

// Back from the finder, a question, a message or a view
void RouteView::resume() {
    if (state == CHOOSING && routeWaypointFinder.set) {
        route_point_t point;
        const bool added = routeBook.addWaypoint(routeSlot, insertAfter, routeWaypointFinder.choice().number, &point);
        state = ROWS;
        screen.message.show(this, added ? "Waypoint added" : "NOT added");
        return;
    }

    if (state == REMOVING && question.set && question.goAhead) {
        const bool removed = routeBook.removePoint(removing);
        state = ROWS;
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

    state = ROWS;
    draw();
}


void RouteView::released() {
    shown.reset();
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


// ************** The current leg

void CurrentLeg::enter() {
    // The route followed: some 5 KB, from the heap while the leg is drawn
    std::unique_ptr<shown_route_t> held;

    if (!hold_page_memory(held, name)) {
        screen.message.show(parent, NO_MEMORY_TEXT);
        return;
    }

    shown_route_t &followed = *held;
    route_t active;
    const bool following = routeBook.activeRoute(&active) && load_route(active.slot, &followed);
    uint32_t to = 0;

    while (following && to < followed.count && followed.points[to].slot != active.heading) {
        to++;
    }

    if (!following || to == 0 || to >= followed.count) {
        screen.message.show(parent, "No route followed\nA route's leg,\nEnter, 6 follows it");
        return;
    }

    char from[24];
    char toName[24];
    point_name(from, sizeof(from), followed.points[to - 1]);
    point_name(toName, sizeof(toName), followed.points[to]);

    screen.clearScreen();
    screen.printf("%.12s, leg %lu of %lu\n", followed.route.name.buffer, (unsigned long) to,
                  (unsigned long) followed.count - 1);
    screen.printf("%.10s - %.10s\n", from, toName);

    double course = 0;
    double distance = 0;
    const bool ends = leg_rhumb(followed, to - 1, &course, &distance);
    char bearing[24];
    format_heading(bearing, sizeof(bearing), course, followed.points[to - 1].position);

    if (ends) {
        screen.printf("%s %.1f nm\n", bearing, distance);
    } else {
        screen.println("a waypoint missing");
    }

    screen.println();
    screen.println("1: Leg completed");
    screen.print("2: Stop following");
    screen.update();
}

bool CurrentLeg::notifyCharacter(const char c) {
    char text[MESSAGE_LENGTH];

    if (c == '2') {
        const bool stopped = routeBook.stopFollowing();
        screen.message.show(parent, stopped ? "No longer following" : "NOT stopped");
        return false;
    }

    if (c != '1') {
        return false;
    }

    const route_leg_t leg = routeBook.nextLeg();

    if (!leg.travel.travelled) {
        snprintf(text, sizeof(text), "Nothing travelled%s%s", leg.travel.originMissing ? "\nNo origin set" : "",
                 leg.travel.destinationMissing ? "\nNo destination set" : "");
        screen.message.show(parent, text);
        return false;
    }

    if (leg.finished) {
        snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\nRoute done: the\nlast point the origin%s",
                 leg.travel.leg, leg.travel.odometer, leg.saved ? "" : "\nNOT saved");
        screen.message.show(parent, text);
        return false;
    }

    if (!leg.started) {
        snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\nThe next point's\nwaypoint is not there",
                 leg.travel.leg, leg.travel.odometer);
        screen.message.show(parent, text);
        return false;
    }

    snprintf(text, sizeof(text), "Leg %.1f nm\nOdometer %.1f nm\nNow to %.16s%s", leg.travel.leg, leg.travel.odometer,
             leg.to.name.buffer, leg.saved ? "" : "\nNOT saved");
    screen.message.show(parent, text, leg.to.position);
    return false;
}
