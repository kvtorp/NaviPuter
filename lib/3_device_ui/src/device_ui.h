//
// The screens of the device itself: its clock, and the self test
//

#ifndef NAVIPUTER_DEVICE_UI_H
#define NAVIPUTER_DEVICE_UI_H

#include <screen.h>


class DisplayDate : public CalculationBase {
public:
    DisplayDate() : CalculationBase("Display Date") { }

protected:
    void enter() override;
};


class DisplayTime : public CalculationBase {
public:
    DisplayTime() : CalculationBase("Display Time") { }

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


/*
 * Runs every check of the self test: the maths, the files on the card, the almanac and the horizon against outside
 * references, and fixes from made-up sights. Each check is a line on Serial, PASS or FAIL with its values; the screen
 * shows the count per suite. The fixes use the self test's own working files, never the navigator's
 */
class SelfTest : public CalculationBase {
public:
    SelfTest() : CalculationBase("Self test") { }

protected:
    void enter() override;
};

#endif //NAVIPUTER_DEVICE_UI_H
