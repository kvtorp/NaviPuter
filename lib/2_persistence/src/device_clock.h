//
// The device clock, part of the persistent state of the device: the time the navigator set, and the screens
// that show and set it
//

#ifndef NAVIPUTER_DEVICE_CLOCK_H
#define NAVIPUTER_DEVICE_CLOCK_H

#include <basic_types.h>
#include <screen.h>

// The device clock: the time the navigator set, kept in the record. Not a running clock
void load_now();
void set_now(timepoint_t n);
timepoint_t get_now();


class DisplayDate : public CalculationBase {
public:
    explicit DisplayDate()
        : CalculationBase("Display Date") {
    }

    void display() override;
};


class DisplayTime : public CalculationBase {
public:
    explicit DisplayTime()
        : CalculationBase("Display Time") {
    }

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

#endif //NAVIPUTER_DEVICE_CLOCK_H
