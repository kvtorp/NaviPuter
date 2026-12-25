//
// Passage > Compass (info/magnetic.md): the deviation of the boat's compass at any heading, the curve it comes from,
// the observations the curve is fitted to, a deviation card's entries typed in, and the log cleared
//

#ifndef NAVIPUTER_COMPASS_UI_H
#define NAVIPUTER_COMPASS_UI_H
#include <screen.h>
#include <compass_log.h>

// The deviation at a compass heading, by default the course as the compass would steer it: the heading in compass,
// magnetic and true, with the deviation and the variation between them
class DeviationAtHeading : public ScalarWizard {
public:
    DeviationAtHeading() : ScalarWizard("Deviation") { }

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    const char *currentLabel() const override { return "Course"; }

    double circle() const override { return 360; }

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;
};

// The curve: how many observations and terms, A to E, and the residuals where there are more observations than terms
class DeviationCurveView : public View {
public:
    DeviationCurveView() : View("Curve") { }

protected:
    void enter() override;
};

// One observation of the log: 1 leaves it out of the curve or takes it back in, W deletes it after the question, which
// 0 answers; Esc goes back to the list
class CompassDetail : public View {
public:
    CompassDetail() : View("Observation") { }

    void setObservation(const compass_observation_t &shown) {
        observation = shown;
    }

    bool notifyCharacter(char c) override;

    void resume() override;

protected:
    void enter() override;

private:
    compass_observation_t observation;
    YesNoInput confirm;
    char question[48] = {};
    bool confirming = false;
};

// The observations of the log, a window of lines, each under its choice key: the arrows scroll, - and = a page, a key
// opens that observation. Marked x where left out of the curve
class CompassList : public View {
public:
    CompassList() : View("Observations") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    uint32_t first = 0;
    CompassDetail detail;

    void draw();
};


// A deviation card's entry, as the wizard gathers it
typedef struct card_entry_t {
    bool headingSet = false;
    bool deviationSet = false;
    double heading = 0;         // degrees, compass
    double deviation = 0;       // degrees, east positive
} card_entry_t;

class CardHeadingWizard : public ScalarWizard {
public:
    explicit CardHeadingWizard(card_entry_t *entry) : ScalarWizard("Compass heading"), entry(entry) { }

protected:
    void printQuestion() override;

    double circle() const override { return 360; }

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;

private:
    card_entry_t *const entry;
};

// The deviation the card gives at the heading: east positive, west typed with a minus
class CardDeviationWizard : public ScalarWizard {
public:
    explicit CardDeviationWizard(card_entry_t *entry) : ScalarWizard("Deviation"), entry(entry) { }

    bool notifyCharacter(char c) override;

protected:
    void printQuestion() override;

    double lowest() const override { return -45; }

    double highest() const override { return 45; }

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;

private:
    card_entry_t *const entry;
};

// The entry added to the log, and what the curve is now
class CardEntryResult : public CalculationBase {
public:
    explicit CardEntryResult(const card_entry_t *entry) : CalculationBase("Card entry"), entry(entry) { }

protected:
    void enter() override;

private:
    const card_entry_t *const entry;
};

// Passage > Compass > New card entry: the compass heading, then the deviation the card gives there, asked afresh; Esc
// at either leaves, nothing added
class CardEntryWizard : public WizardBase {
public:
    CardEntryWizard() : WizardBase("New card entry") { }

    void resume() override;

protected:
    void enter() override;

private:
    enum { HEADING, DEVIATION } state = HEADING;
    card_entry_t entry;
    CardHeadingWizard headingWizard{&entry};
    CardDeviationWizard deviationWizard{&entry};
    CardEntryResult result{&entry};
};

// Every observation of the log taken out, as for another boat or a compass moved
class ClearCompassLog : public GuardedAction {
public:
    ClearCompassLog() : GuardedAction("Clear") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};

#endif //NAVIPUTER_COMPASS_UI_H
