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

protected:
    void enter() override;
};


class DisplayTime : public CalculationBase {
public:
    explicit DisplayTime()
        : CalculationBase("Display Time") {
    }

protected:
    void enter() override;
};


class DateWizard : public WizardBase {
public:
    DateWizard() : WizardBase("Set date") { }

    void resume() override;

protected:
    void enter() override;

private:
    TripleInput dateInput{"Enter date", "yyyy-mm-dd"};
};


class TimeWizard : public WizardBase {
public:
    TimeWizard() : WizardBase("Set time") { }

    void resume() override;

protected:
    void enter() override;

private:
    TripleInput timeInput{"Enter UTC time", "hh-mm-ss, 24h format"};
};

#endif //NAVIPUTER_DEVICE_CLOCK_H
