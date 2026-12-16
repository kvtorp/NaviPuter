//
// The screens of the navigation calculations: each runs its calculation from navigation.h, and shows the outcome
//

#ifndef NAVIPUTER_CALCULATIONS_H
#define NAVIPUTER_CALCULATIONS_H

#include <screen.h>
#include <navigation.h>
#include <geodesy.h>


/*
 * A position a calculation needs, asked with the choices of the place's own menu: typed, from the last fix, from a
 * waypoint, the same pages. Back to the calculation once the place is set; a choice that did not set it, such as From
 * last fix with no fix, comes back to the choices, and Esc abandons
 */
class PlaceStep : public MenuBase {
public:
    // heading: what is missing, such as "No origin set"; origin: the place it sets, else the destination
    PlaceStep(const char *heading, bool origin);

    void resume() override;

private:
    const bool origin;
};


/*
 * A guided calculation: asks for each value still missing, by the page that sets it, then calculates. A step left
 * without its value, by Esc or an entry that is not valid, abandons the calculation. The result shows until a key is
 * pressed, then back where the calculation was opened
 */
class GuidedCalculation : public WizardBase {
public:
    explicit GuidedCalculation(const char *n) : WizardBase(n) { }

    void resume() override;

protected:
    void enter() override;

    // The page that asks for the first value still missing; nullptr when none is
    virtual Page *missingStep() = 0;

    virtual Page *calculation() = 0;

private:
    // The step opened last
    Page *asked = nullptr;

    void askNext();
};


class LoxoDistanceCalculation : public CalculationBase {
public:
    LoxoDistanceCalculation() : CalculationBase("Distance Ori/Dest") { }

protected:
    void enter() override;
};


// The course and distance from the origin to the destination; asks for either if missing
class LoxoDistanceWizard : public GuidedCalculation {
public:
    // The steps that set the origin and the destination, as their menus do
    LoxoDistanceWizard(Page *originWizard, Page *destinationWizard)
        : GuidedCalculation("Distance Ori/Dest"), originWizard(originWizard), destinationWizard(destinationWizard) { }

protected:
    Page *missingStep() override;

    Page *calculation() override { return &result; }

private:
    Page *const originWizard;
    Page *const destinationWizard;
    LoxoDistanceCalculation result;
};


// The great circle is cut into rhumb legs of at most this length, the lines to steer
constexpr double GREAT_CIRCLE_LEG_NM = 300;
// Half the earth's circumference in legs of 300 nm, and the destination
constexpr uint32_t GREAT_CIRCLE_MAX_LEGS = 37;

/*
 * The great circle from the origin to the destination, a geodesic of the ellipsoid: on the first page its distance,
 * the courses at the start and on arrival, the rhumb line's distance beside it, the rhumb legs' total, and the vertex;
 * then the points that cut it into legs of equal length, at most 300 nm, each with its leg's rhumb course and distance.
 * The arrows and - and = turn the pages. Nothing is stored
 */
class GreatCircleCalculation : public CalculationBase {
public:
    GreatCircleCalculation() : CalculationBase("Great circle") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    geodesic_t geodesic;
    double rhumbDistance = 0;
    double legsDistance = 0;
    uint32_t legs = 0;
    position_coords points[GREAT_CIRCLE_MAX_LEGS + 1] = {};
    double legCourse[GREAT_CIRCLE_MAX_LEGS] = {};
    double legDistance[GREAT_CIRCLE_MAX_LEGS] = {};
    uint32_t page = 0;

    void draw();
    void drawSummary();
    void drawPoints();
};


// The great circle from the origin to the destination; asks for either if missing
class GreatCircleWizard : public GuidedCalculation {
public:
    // The steps that set the origin and the destination, as their menus do
    GreatCircleWizard(Page *originWizard, Page *destinationWizard)
        : GuidedCalculation("Great circle"), originWizard(originWizard), destinationWizard(destinationWizard) { }

protected:
    Page *missingStep() override;

    Page *calculation() override { return &result; }

private:
    Page *const originWizard;
    Page *const destinationWizard;
    GreatCircleCalculation result;
};


class LoxoDestinationCalculation : public CalculationBase {
public:
    LoxoDestinationCalculation() : CalculationBase("Destin. Ori/Crs") { }

protected:
    void enter() override;
};


// The destination from the origin, the course and the distance; asks for what is missing. Speed and duration stand in
// for the distance when both are set
class LoxoDestinationWizard : public GuidedCalculation {
public:
    // The wizards of the menu
    LoxoDestinationWizard(Page *originWizard, Page *courseWizard, Page *distanceWizard)
        : GuidedCalculation("Destin. Ori/Crs"), originWizard(originWizard), courseWizard(courseWizard),
          distanceWizard(distanceWizard) { }

protected:
    Page *missingStep() override;

    Page *calculation() override { return &result; }

private:
    Page *const originWizard;
    Page *const courseWizard;
    Page *const distanceWizard;
    LoxoDestinationCalculation result;
};


// The calculation for the offset the wizard holds
class CourseOffsetCalculation : public CalculationBase {
public:
    explicit CourseOffsetCalculation(const course_offset_t *offset)
        : CalculationBase("Course offset"), offset(offset) { }

protected:
    void enter() override;

private:
    const course_offset_t *const offset;
};


// The distance to pass the destination by, into the offset the wizard holds
class OffsetDistanceWizard : public ScalarWizard {
public:
    explicit OffsetDistanceWizard(course_offset_t *offset) : ScalarWizard("Offset Distance"), offset(offset) { }

protected:
    void printQuestion() override;

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;

private:
    course_offset_t *const offset;
};


// 1 passes by port, 0 by starboard, at the keyboard's left and right ends; into the offset the wizard holds
class OffsetDirectionWizard : public Page {
public:
    explicit OffsetDirectionWizard(course_offset_t *offset) : Page("Offset Course"), offset(offset) { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    course_offset_t *const offset;
};


/*
 * The course offset: origin and destination if they are not set, then the distance to pass the destination by and the
 * side, asked afresh each time
 */
class CourseOffsetCalculationWizard : public GuidedCalculation {
public:
    // The steps that set the origin and the destination, as their menus do
    CourseOffsetCalculationWizard(Page *originWizard, Page *destinationWizard)
        : GuidedCalculation("Calculate Offset"), originWizard(originWizard), destinationWizard(destinationWizard) { }

protected:
    void enter() override;

    Page *missingStep() override;

    Page *calculation() override { return &result; }

private:
    Page *const originWizard;
    Page *const destinationWizard;

    // Before the steps that are given it
    course_offset_t offset;

    OffsetDistanceWizard distanceWizard{&offset};
    OffsetDirectionWizard directionWizard{&offset};
    CourseOffsetCalculation result{&offset};
};

#endif //NAVIPUTER_CALCULATIONS_H
