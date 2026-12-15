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

#endif //NAVIPUTER_NAVIGATION_VALUES_H
