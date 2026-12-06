//
// The screens of the device itself: its clock, its health, the self test, and the file check and repair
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

/*
 * Reads every file through, every copy of the data files on its own (file_check.h). Copies found damaged are marked,
 * and repaired at once, as File repair does. The screen shows the counts, Serial the details
 */
class FileCheck : public CalculationBase {
public:
    FileCheck() : CalculationBase("File check") { }

protected:
    void enter() override;
};


// Repairs what the last file check, or a read, marked damaged, and nothing else
class FileRepair : public CalculationBase {
public:
    FileRepair() : CalculationBase("File repair") { }

protected:
    void enter() override;
};

/*
 * The health of the device and its data files, as the system store keeps it: the card, the boots, the last self test
 * and file check, the read errors and repairs, and every copy of every data file. Pages turned with ; and .
 */
class HealthScreen : public View {
public:
    HealthScreen() : View("Health") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    uint8_t page = 0;

    void draw();
};

#endif //NAVIPUTER_DEVICE_UI_H
