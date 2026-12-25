//
// The navigation values kept in the persistence record: origin, destination, course, distance, speed, duration and
// the odometer. For each, the wizard that sets it, and the screens that show and clear it
//

#ifndef NAVIPUTER_NAVIGATION_VALUES_H
#define NAVIPUTER_NAVIGATION_VALUES_H

#include <screen.h>


class OriginPointWizard : public PointWizard {
public:
    OriginPointWizard() : PointWizard("Set Origin") {}

protected:
    void done() override;

    bool reference(position_coords *position) const override;
};


class DestinationPointWizard : public PointWizard {
public:
    DestinationPointWizard() : PointWizard("Set Destination") {}

protected:
    void done() override;

    bool reference(position_coords *position) const override;
};


class CourseWizard : public ScalarWizard {
public:
    CourseWizard() : ScalarWizard("Set Course") { }

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    double circle() const override { return 360; }

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;
};


class DistanceWizard : public ScalarWizard {
public:
    DistanceWizard() : ScalarWizard("Set Distance") { }

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;
};


// Knots
class SpeedWizard : public ScalarWizard {
public:
    SpeedWizard() : ScalarWizard("Set Speed") { }

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;
};


// Hours, with a decimal fraction
class DurationWizard : public ScalarWizard {
public:
    DurationWizard() : ScalarWizard("Set Duration") { }

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;
};


class DisplayOrigin : public CalculationBase {
public:
    DisplayOrigin() : CalculationBase("Display Origin") { }

protected:
    void enter() override;
};


class ClearOrigin : public GuardedAction {
public:
    ClearOrigin() : GuardedAction("Clear Origin") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


class DisplayDestination : public CalculationBase {
public:
    DisplayDestination() : CalculationBase("Display Destination") { }

protected:
    void enter() override;
};


class ClearDestination : public GuardedAction {
public:
    ClearDestination() : GuardedAction("Clear Destination") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


class DisplayCourse : public CalculationBase {
public:
    DisplayCourse() : CalculationBase("Display Course") { }

protected:
    void enter() override;
};


class ClearCourse : public GuardedAction {
public:
    ClearCourse() : GuardedAction("Clear Course") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


class DisplayDistance : public CalculationBase {
public:
    DisplayDistance() : CalculationBase("Display Distance") { }

protected:
    void enter() override;
};


class ClearDistance : public GuardedAction {
public:
    ClearDistance() : GuardedAction("Clear Distance") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


class DisplaySpeed : public CalculationBase {
public:
    DisplaySpeed() : CalculationBase("Display Speed") { }

protected:
    void enter() override;
};


class ClearSpeed : public GuardedAction {
public:
    ClearSpeed() : GuardedAction("Clear Speed") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


class DisplayDuration : public CalculationBase {
public:
    DisplayDuration() : CalculationBase("Display Duration") { }

protected:
    void enter() override;
};


class ClearDuration : public GuardedAction {
public:
    ClearDuration() : GuardedAction("Clear Duration") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


// The odometer has no setter: it grows by travelling to the destination, and starts again from zero when cleared

class DisplayOdometer : public CalculationBase {
public:
    DisplayOdometer() : CalculationBase("Display Odometer") { }

protected:
    void enter() override;
};


class ClearOdometer : public GuardedAction {
public:
    ClearOdometer() : GuardedAction("Clear Odometer") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


// The leg from the origin to the destination, straight through, onto the odometer; the destination becomes the origin
class TravelToDestination : public CalculationBase {
public:
    TravelToDestination() : CalculationBase("Travel to Dest.") { }

protected:
    void enter() override;
};


/*
 * The values on value pages (info/menus.md): each shown with where it came from, its keys under it. The pages that act
 * on them are given by the menu tree, as they are also asked for by the calculations that find a value missing
 */

// The origin or the destination: the position on two lines, and set or calculated
class PlaceValue : public ValuePage {
public:
    explicit PlaceValue(const bool origin) : ValuePage(origin ? "Origin" : "Destination"), origin(origin) { }

protected:
    uint8_t describe() override;

private:
    const bool origin;
};

// A course, speed, distance or duration: the value with its unit, and set or calculated
class ScalarValue : public ValuePage {
public:
    enum scalar_kind_t { COURSE, SPEED, DISTANCE, DURATION };

    explicit ScalarValue(const scalar_kind_t kind)
        : ValuePage(kind == COURSE ? "Course" : kind == SPEED ? "Speed" : kind == DISTANCE ? "Distance" : "Duration"),
          kind(kind) { }

protected:
    uint8_t describe() override;

private:
    const scalar_kind_t kind;
};

// The odometer: the distance travelled since it was cleared
class OdometerValue : public ValuePage {
public:
    OdometerValue() : ValuePage("Odometer") { }

protected:
    uint8_t describe() override;
};

// How headings are shown and typed: 1 true, 2 magnetic by the variation where they are steered from, 3 compass by the
// deviation curve as well (info/magnetic.md); kept at once. Other keys nothing, Esc leaves
class HeadingsChoice : public View {
public:
    HeadingsChoice() : View("Headings") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    void draw();
};

#endif //NAVIPUTER_NAVIGATION_VALUES_H
