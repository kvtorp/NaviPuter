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
};


class DestinationPointWizard : public PointWizard {
public:
    DestinationPointWizard() : PointWizard("Set Destination") {}

protected:
    void done() override;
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


class ClearOrigin : public CalculationBase {
public:
    ClearOrigin() : CalculationBase("Clear Origin") { }

protected:
    void enter() override;
};


class DisplayDestination : public CalculationBase {
public:
    DisplayDestination() : CalculationBase("Display Destination") { }

protected:
    void enter() override;
};


class ClearDestination : public CalculationBase {
public:
    ClearDestination() : CalculationBase("Clear Destination") { }

protected:
    void enter() override;
};


class DisplayCourse : public CalculationBase {
public:
    DisplayCourse() : CalculationBase("Display Course") { }

protected:
    void enter() override;
};


class ClearCourse : public CalculationBase {
public:
    ClearCourse() : CalculationBase("Clear Course") { }

protected:
    void enter() override;
};


class DisplayDistance : public CalculationBase {
public:
    DisplayDistance() : CalculationBase("Display Distance") { }

protected:
    void enter() override;
};


class ClearDistance : public CalculationBase {
public:
    ClearDistance() : CalculationBase("Clear Distance") { }

protected:
    void enter() override;
};


class DisplaySpeed : public CalculationBase {
public:
    DisplaySpeed() : CalculationBase("Display Speed") { }

protected:
    void enter() override;
};


class ClearSpeed : public CalculationBase {
public:
    ClearSpeed() : CalculationBase("Clear Speed") { }

protected:
    void enter() override;
};


class DisplayDuration : public CalculationBase {
public:
    DisplayDuration() : CalculationBase("Display Duration") { }

protected:
    void enter() override;
};


class ClearDuration : public CalculationBase {
public:
    ClearDuration() : CalculationBase("Clear Duration") { }

protected:
    void enter() override;
};


// The odometer has no setter: it grows by travelling to the destination, and starts again from zero when cleared

class DisplayOdometer : public CalculationBase {
public:
    DisplayOdometer() : CalculationBase("Display Odometer") { }

protected:
    void enter() override;
};


class ClearOdometer : public CalculationBase {
public:
    ClearOdometer() : CalculationBase("Clear Odometer") { }

protected:
    void enter() override;
};


// The leg from the origin to the destination, straight through, onto the odometer; the destination becomes the origin
class TravelToDestination : public CalculationBase {
public:
    TravelToDestination() : CalculationBase("Travel to Dest.") { }

protected:
    void enter() override;
};

#endif //NAVIPUTER_NAVIGATION_VALUES_H
