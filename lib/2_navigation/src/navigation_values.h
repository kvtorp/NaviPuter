//
// The navigation values kept in the persistence record: origin, destination, course and distance. For each, the
// wizard that sets it, and the screens that show and clear it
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
    explicit CourseWizard()
        : ScalarWizard("Set Course") {
    }

protected:
    void printQuestion() override;

    void done() override;
};


class DistanceWizard : public ScalarWizard {
public:
    explicit DistanceWizard()
        : ScalarWizard("Set Distance") {
    }

protected:
    void printQuestion() override;

    void done() override;
};


class DisplayOrigin : public CalculationBase {
public:
    explicit DisplayOrigin()
        : CalculationBase("Display Origin") {
    }

protected:
    void enter() override;
};


class ClearOrigin : public CalculationBase {
public:
    explicit ClearOrigin()
        : CalculationBase("Clear Origin") {
    }

protected:
    void enter() override;
};


class DisplayDestination : public CalculationBase {
public:
    explicit DisplayDestination()
        : CalculationBase("Display Destination") {
    }

protected:
    void enter() override;
};


class ClearDestination : public CalculationBase {
public:
    explicit ClearDestination()
        : CalculationBase("Clear Destination") {
    }

protected:
    void enter() override;
};


class DisplayCourse : public CalculationBase {
public:
    explicit DisplayCourse()
        : CalculationBase("Display Course") {
    }

protected:
    void enter() override;
};


class ClearCourse : public CalculationBase {
public:
    explicit ClearCourse()
        : CalculationBase("Clear Course") {
    }

protected:
    void enter() override;
};


class DisplayDistance : public CalculationBase {
public:
    explicit DisplayDistance()
        : CalculationBase("Display Distance") {
    }

protected:
    void enter() override;
};


class ClearDistance : public CalculationBase {
public:
    explicit ClearDistance()
        : CalculationBase("Clear Distance") {
    }

protected:
    void enter() override;
};

#endif //NAVIPUTER_NAVIGATION_VALUES_H
