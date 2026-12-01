//
// The screens of the device itself: its clock, and the checks of its own correctness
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


// The right ascension and declination of Venus, Mars, Jupiter and the Moon at a fixed time, to compare with an
// outside almanac
class AlmanacTest : public CalculationBase {
public:
    AlmanacTest() : CalculationBase("Test almanac") { }

protected:
    void enter() override;

private:
    void printBody(uint8_t body);
};


// Reads every file on the card through; the count of each verdict here, the details on Serial
class CheckStarFiles : public CalculationBase {
public:
    CheckStarFiles() : CalculationBase("Check star files") { }

protected:
    void enter() override;
};

#endif //NAVIPUTER_DEVICE_UI_H
