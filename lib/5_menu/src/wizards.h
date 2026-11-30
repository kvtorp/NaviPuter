#ifndef NAVIPUTER_WIZARDS_H
#define NAVIPUTER_WIZARDS_H

#include <screen.h>


class WizardBase : public KeyboardListener {
public:
    explicit WizardBase(const char *n)
        : KeyboardListener(n) {
    }

    void display() override = 0;
    bool notifyCharacter(char c) override;
    void notifyEsc() override;
    void notifyTab() override;
    void notifyDel() override;
    void notifyEnter() override;
};


class PointWizard : public WizardBase {

public:

    explicit PointWizard(const char *n);

    void display() override;
    void setParent(KeyboardListener *p) override;

protected:

    enum {
        LATITUDE,
        LONGITUDE,
        DONE
    } state;
    LatitudeInput *latIn;
    LongitudeInput *lonIn;

    virtual void done() = 0;
};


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


class ScalarWizard : public WizardBase {

public:
    explicit ScalarWizard(const char *n)
        : WizardBase(n) {
    }

    void display() override = 0;
    void setParent(KeyboardListener *p) override;
    bool notifyCharacter(char c) override;
    void notifyTab() override;
    void notifyDel() override;
    void notifyEnter() override;

protected:

    double input = 0;
    virtual void done() = 0;
};


class CourseWizard : public ScalarWizard {

public:
    explicit CourseWizard()
        : ScalarWizard("Set Course") {
    }

    void display() override;

protected:
    void done() override;
};



class DistanceWizard : public ScalarWizard {

public:
    explicit DistanceWizard()
        : ScalarWizard("Set Distance") {
    }

    void display() override;

protected:
    void done() override;
};


// Settings, kept in the persistence record

// Height of eye in meters, taken into each new observation
class HeightOfEyeWizard : public ScalarWizard {
public:
    explicit HeightOfEyeWizard()
        : ScalarWizard("Height of eye") {
    }

    void display() override;

protected:
    void done() override;
};

// CEP75 / CEP50 above which a fix has a heavy tail; to be calibrated
class ShapeRatioWizard : public ScalarWizard {
public:
    explicit ShapeRatioWizard()
        : ScalarWizard("Shape ratio") {
    }

    void display() override;

protected:
    void done() override;
};


class OffsetDistanceWizard : public ScalarWizard {
public:
    explicit OffsetDistanceWizard()
        : ScalarWizard("Offset Distance") {
    }

    void display() override;

protected:
    void done() override;
};

class OffsetDirectionWizard : public KeyboardListener {
public:
    explicit OffsetDirectionWizard()
        : KeyboardListener("Offset Course") {
    }

    void display() override;
    bool notifyCharacter(char c) override;
    void notifyEsc() override;
    void notifyTab() override;
    void notifyDel() override;
    void notifyEnter() override;
};


class CourseOffsetCalculationWizard : public WizardBase {

public:

    CourseOffsetCalculationWizard();

    void display() override;
};



class DateWizard : public WizardBase {

public:

    DateWizard() : WizardBase("Set date") {}

    void display() override;
    void setParent(KeyboardListener *p) override;

protected:

    enum {
        DATE,
        DONE
    } state = DATE;

    DateInput dateInput = DateInput();

};

class TimeWizard : public WizardBase {

public:

    TimeWizard() : WizardBase("Set time") {}

    void display() override;
    void setParent(KeyboardListener *p) override;

protected:

    enum {
        TIME,
        DONE
    } state = TIME;

    TimeInput timeInput = TimeInput();

};





#endif //NAVIPUTER_WIZARDS_H