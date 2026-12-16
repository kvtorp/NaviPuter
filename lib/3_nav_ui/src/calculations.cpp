#include "calculations.h"
#include <persistence.h>
#include <places.h>
#include <angles.h>


// The values a calculation could not do without, a line each
static void print_missing(const bool missing, const char *line) {
    if (missing) {
        screen.println(line);
    }
}


static void print_not_saved(const bool saved) {
    if (!saved) {
        screen.println("NOT saved");
    }
}


// Hours as h:mm, rounded to the minute
static void print_duration(const double hours) {
    const long minutes = lround(hours * 60);

    screen.printTime((int) (minutes / 60), (int) (minutes % 60));
}


void LoxoDistanceCalculation::enter() {
    screen.clearScreen();

    const course_distance_t result = calculate_course_distance(places.origin(), places.destination());

    print_missing(result.originMissing, "No origin set");
    print_missing(result.destinationMissing, "No destination set");

    if (!result.calculated) {
        screen.update();
        return;
    }

    char bearing[24];
    format_bearing(bearing, sizeof(bearing), result.course);
    screen.printf("Course: %s\n", bearing);
    screen.printf("Distance: %.1f nm\n", result.distance);

    if (result.durationCalculated) {
        screen.print("Time: ");
        print_duration(result.duration);
    }

    if (result.speedCalculated) {
        screen.printf("Speed: %.1f kn\n", result.speed);
    }

    print_not_saved(result.saved);
    screen.update();
}


void LoxoDestinationCalculation::enter() {
    screen.clearScreen();

    const destination_t result = calculate_destination(places.origin());

    print_missing(result.originMissing, "No origin set");
    print_missing(result.courseMissing, "No course set");
    print_missing(result.distanceMissing, "No distance set");
    print_missing(result.poleReached, "Course reaches pole");

    if (!result.calculated) {
        screen.update();
        return;
    }

    const bool kept = places.setDestination(result.destination, CALCULATED);

    screen.println("Destination:");
    screen.printPosition(result.destination);
    print_not_saved(result.saved && kept);
    screen.update();
}


void CourseOffsetCalculation::enter() {
    screen.clearScreen();

    const course_offset_result_t result = calculate_course_offset(*offset, places.origin(), places.destination());
    const bool cleared = !result.destinationPassed || places.clearDestination();

    print_missing(result.toDestination.originMissing, "No origin set");
    print_missing(result.toDestination.destinationMissing, "No destination set");

    if (!result.toDestination.calculated) {
        screen.update();
        return;
    }

    if (result.within) {
        screen.println("ALREADY WITHIN");
        screen.printf("%.1f nm of destination\n", offset->distance.value);
        screen.printf("Distance %.1f nm\n", result.toDestination.distance);
        screen.println("No course set");
        print_not_saved(result.saved);
        screen.update();
        return;
    }

    char base[24];
    char course[24];
    format_bearing(base, sizeof(base), result.toDestination.course);
    format_bearing(course, sizeof(course), result.course);
    screen.printf("Base course: %s\n", base);
    screen.printf("Course offset: %.1f°\n", result.offset);
    screen.printf("New course: %s\n", course);
    print_not_saved(result.saved && cleared);
    screen.update();
}


void OffsetDistanceWizard::printQuestion() {
    screen.println("Distance to pass");
    screen.println("destination by, nm");
}

void OffsetDistanceWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.1f nm", value);
}


void OffsetDistanceWizard::done() {
    offset->distance.value = input;
    offset->distance.provenance = PROVIDED;

    leave();
}


void OffsetDirectionWizard::enter() {
    screen.clearScreen();
    screen.println("Choose side");
    screen.println("1: Pass by Port");
    screen.println("0: Pass by Starboard");
    screen.update();
}


bool OffsetDirectionWizard::notifyCharacter(const char c) {
    switch (c) {
        case '0':
            offset->direction.value = 1;
            offset->direction.provenance = PROVIDED;
            leave();
            break;

        case '1':
            offset->direction.value = -1;
            offset->direction.provenance = PROVIDED;
            leave();
            break;
    }

    return false;
}


// ************** Guided calculations

PlaceStep::PlaceStep(const char *missing, const bool origin) : MenuBase("Place"), origin(origin) {
    heading = missing;
}

void PlaceStep::resume() {
    const position_p place = origin ? places.origin() : places.destination();

    if (place.provenance == NOT_SET) {
        enter();
        return;
    }

    leave();
}


void GuidedCalculation::enter() {
    asked = nullptr;
    askNext();
}


void GuidedCalculation::resume() {
    askNext();
}


void GuidedCalculation::askNext() {
    Page *step = missingStep();

    // The step just asked for came back without its value: Esc, or not a valid entry
    if (step != nullptr && step == asked) {
        leave();
        return;
    }

    asked = step;

    if (step == nullptr) {
        calculation()->open(parent);
        return;
    }

    step->open(this);
}


Page *LoxoDistanceWizard::missingStep() {
    if (places.origin().provenance == NOT_SET) {
        return originWizard;
    }

    if (places.destination().provenance == NOT_SET) {
        return destinationWizard;
    }

    return nullptr;
}


// As calculate_destination has them
Page *LoxoDestinationWizard::missingStep() {
    const scalar_p distance = Persistence.getDistance();
    const scalar_p speed = Persistence.getSpeed();
    const scalar_p duration = Persistence.getDuration();
    const bool distanceSet = distance.provenance != NOT_SET && distance.value != 0;
    const bool speedSet = speed.provenance != NOT_SET && speed.value != 0;
    const bool durationSet = duration.provenance != NOT_SET && duration.value != 0;

    if (places.origin().provenance == NOT_SET) {
        return originWizard;
    }

    if (Persistence.getCourse().provenance == NOT_SET) {
        return courseWizard;
    }

    if (!distanceSet && !(speedSet && durationSet)) {
        return distanceWizard;
    }

    return nullptr;
}


void CourseOffsetCalculationWizard::enter() {
    // The offset only shapes one course
    offset = course_offset_t{};

    GuidedCalculation::enter();
}


Page *CourseOffsetCalculationWizard::missingStep() {
    if (places.origin().provenance == NOT_SET) {
        return originWizard;
    }

    if (places.destination().provenance == NOT_SET) {
        return destinationWizard;
    }

    if (offset.distance.provenance == NOT_SET) {
        return &distanceWizard;
    }

    if (offset.direction.provenance == NOT_SET) {
        return &directionWizard;
    }

    return nullptr;
}


// A position on one line, as 60°46.7'N 22°23.2'W
static void format_position_line(char *text, const size_t size, const position_coords &position) {
    char latitude[16];
    char longitude[16];
    format_dm(latitude, sizeof(latitude), fabs(position.latitude));
    format_dm(longitude, sizeof(longitude), fabs(position.longitude));
    snprintf(text, size, "%s%c %s%c", latitude, position.latitude < 0 ? 'S' : 'N', longitude,
             position.longitude < 0 ? 'W' : 'E');
}

// The points on a page, each with the leg from it on the line below
static constexpr uint32_t GREAT_CIRCLE_POINTS_PER_PAGE = 3;

void GreatCircleCalculation::enter() {
    page = 0;
    const position_coords &from = places.origin().position;
    const position_coords &to = places.destination().position;

    geodesic = geodesic_inverse(from, to);
    double rhumbCourse = 0;
    loxodrome_course_distance(from, to, &rhumbCourse, &rhumbDistance);

    legs = (uint32_t) ceil(geodesic.distance / GREAT_CIRCLE_LEG_NM);
    legs = legs < 1 ? 1 : legs > GREAT_CIRCLE_MAX_LEGS ? GREAT_CIRCLE_MAX_LEGS : legs;
    geodesic_division(from, to, legs, points);
    legsDistance = 0;

    for (uint32_t n = 0; n < legs; n++) {
        loxodrome_course_distance(points[n], points[n + 1], &legCourse[n], &legDistance[n]);
        legsDistance += legDistance[n];
    }

    draw();
}

bool GreatCircleCalculation::notifyCharacter(const char c) {
    const uint32_t pages = 1 + (legs + 1 + GREAT_CIRCLE_POINTS_PER_PAGE - 1) / GREAT_CIRCLE_POINTS_PER_PAGE;

    if (turn_page(c, &page, pages)) {
        draw();
    }

    return false;
}

void GreatCircleCalculation::draw() {
    screen.clearScreen();

    if (page == 0) {
        drawSummary();
    } else {
        drawPoints();
    }

    screen.update();
}

void GreatCircleCalculation::drawSummary() {
    char initial[24];
    char final[24];
    format_bearing(initial, sizeof(initial), geodesic.initialCourse);
    format_bearing(final, sizeof(final), geodesic.finalCourse);

    screen.printf("Great circle %.1f nm\n", geodesic.distance);
    screen.printf("Course %s to %s\n", initial, final);
    screen.printf("Rhumb line %.1f nm\n", rhumbDistance);
    screen.printf("%lu rhumb leg%s %.1f nm\n", (unsigned long) legs, legs == 1 ? "" : "s", legsDistance);

    if (!geodesic.vertexKnown) {
        screen.println("No vertex: along a\nmeridian or the equator");
        return;
    }

    char vertex[32];
    format_position_line(vertex, sizeof(vertex), geodesic.vertex);

    if (geodesic.vertexOnLeg) {
        screen.printf("Vertex, %.1f nm on\n%s\n", geodesic.vertexDistance, vertex);
    } else {
        screen.printf("Vertex past the end\n%s\n", vertex);
    }

    screen.println("Arrows: the points");
}

void GreatCircleCalculation::drawPoints() {
    const uint32_t first = (page - 1) * GREAT_CIRCLE_POINTS_PER_PAGE;
    const uint32_t count = legs + 1;
    const uint32_t last = first + GREAT_CIRCLE_POINTS_PER_PAGE < count ? first + GREAT_CIRCLE_POINTS_PER_PAGE : count;

    screen.printf("Points %lu-%lu of %lu\n", (unsigned long) first + 1, (unsigned long) last, (unsigned long) count);

    for (uint32_t n = first; n < last; n++) {
        char position[32];
        format_position_line(position, sizeof(position), points[n]);
        screen.printf("%lu %s\n", (unsigned long) n + 1, position);

        if (n == legs) {
            screen.println("  Destination");
            continue;
        }

        char course[24];
        format_bearing(course, sizeof(course), legCourse[n]);
        screen.printf("  %s %.1f nm\n", course, legDistance[n]);
    }
}


Page *GreatCircleWizard::missingStep() {
    if (places.origin().provenance == NOT_SET) {
        return originWizard;
    }

    if (places.destination().provenance == NOT_SET) {
        return destinationWizard;
    }

    return nullptr;
}
