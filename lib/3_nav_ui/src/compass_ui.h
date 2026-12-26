//
// Passage > Compass (info/magnetic.md): the deviation of the boat's compass at any heading, the curve it comes from,
// the observations the curve is fitted to, a deviation card's entries typed in, and the log cleared
//

#ifndef NAVIPUTER_COMPASS_UI_H
#define NAVIPUTER_COMPASS_UI_H
#include <screen.h>
#include <compass_log.h>
#include <persistence_types.h>
#include <stars_types.h>
#include <memory>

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
    // note: the second line of the question, what the heading is of
    explicit CardHeadingWizard(card_entry_t *entry, const char *note = "degrees, as the card")
        : ScalarWizard("Compass heading"), entry(entry), note(note) { }

protected:
    void printQuestion() override;

    double circle() const override { return 360; }

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;

private:
    card_entry_t *const entry;
    const char *const note;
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

/*
 * Passage > Compass > Steer by a body (todo 3.3, info/magnetic.md): the bodies above the horizon now at the origin, by
 * azimuth, each with its altitude, a line under its choice key, low ones best (a high body's azimuth is ill defined to
 * point the bow at); the arrows scroll. Then the UTC time it was dead ahead, then the compass heading then. The device
 * finds the body's true azimuth and the variation at that time at the origin, keeps the observation, and shows the
 * deviation it gives and the curve now
 */
class SteerByBody : public WizardBase {
public:
    SteerByBody() : WizardBase("Steer by a body") { }

    bool notifyCharacter(char c) override;

    void resume() override;

protected:
    void enter() override;

    void released() override;

private:
    enum { CHOOSE, TIME, COMPASS } state = CHOOSE;
    plan_situation_t situation;
    // Some 3 KB, from the heap while the page is open
    std::unique_ptr<planned_body_t[]> bodies;
    uint32_t count = 0;
    uint32_t first = 0;
    uint8_t body = 0;
    timepoint_t when;
    TimeInput timeInput{"UTC time, dead ahead"};
    card_entry_t reading;
    CardHeadingWizard compassInput{&reading, "degrees, as read"};
    char context[48] = {};

    void draw();
    void keep();
};

/*
 * Passage > Compass > Variation (todo 3.4, info/magnetic.md): the navigator's own variation, from a chart's compass
 * rose for a charted anomaly, or automatic, the model's. 1 sets it, W goes back to automatic after the 1/0 question
 */
class OwnVariationValue : public ValuePage {
public:
    OwnVariationValue() : ValuePage("Variation") { }

protected:
    uint8_t describe() override;
};

// The own variation, as the wizard gathers it: each step marks itself done, Esc leaves it undone
typedef struct own_entry_t {
    own_variation_t own;
    bool stepDone = false;
} own_entry_t;

// Where the rose is, or the anomaly's middle: by default where the own variation is now, else the origin
class OwnPlaceWizard : public PointWizard {
public:
    explicit OwnPlaceWizard(own_entry_t *entry) : PointWizard("Charted at"), entry(entry) { }

protected:
    void done() override;

    bool reference(position_coords *position) const override;

private:
    own_entry_t *const entry;
};

// One number of the rose's: the variation, its year, the annual change, or how far it holds
class OwnNumberWizard : public ScalarWizard {
public:
    enum own_number_t { OWN_VARIATION, OWN_YEAR, OWN_CHANGE, OWN_RADIUS };

    OwnNumberWizard(own_entry_t *entry, const own_number_t number)
        : ScalarWizard(number == OWN_VARIATION ? "Variation" : number == OWN_YEAR ? "Year" : number == OWN_CHANGE ?
                       "Annual change" : "Radius"), entry(entry), number(number) { }

    bool notifyCharacter(char c) override;

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    const char *currentLabel() const override { return "Default"; }

    double lowest() const override;

    double highest() const override;

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;

private:
    own_entry_t *const entry;
    const own_number_t number;
};

// Settings > Variation > Set: the place, the variation, the rose's year, the annual change and the radius, each asked
// in turn; Esc at any leaves, nothing changed. Kept, and the variation now shown
class OwnVariationWizard : public WizardBase {
public:
    OwnVariationWizard() : WizardBase("Own variation") { }

    void resume() override;

protected:
    void enter() override;

private:
    enum { PLACE, AT_VARIATION, AT_YEAR, AT_CHANGE, AT_RADIUS } state = PLACE;
    own_entry_t entry;
    OwnPlaceWizard placeWizard{&entry};
    OwnNumberWizard variationWizard{&entry, OwnNumberWizard::OWN_VARIATION};
    OwnNumberWizard yearWizard{&entry, OwnNumberWizard::OWN_YEAR};
    OwnNumberWizard changeWizard{&entry, OwnNumberWizard::OWN_CHANGE};
    OwnNumberWizard radiusWizard{&entry, OwnNumberWizard::OWN_RADIUS};

    void keep();
};

// Back to automatic: the own variation cleared, the model's everywhere
class AutomaticVariation : public GuardedAction {
public:
    AutomaticVariation() : GuardedAction("Automatic") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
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
