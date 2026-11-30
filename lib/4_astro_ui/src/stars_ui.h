//
// Created by kvtor on 01/11/2026.
//

#ifndef NAVIPUTER_STARS_UI_H
#define NAVIPUTER_STARS_UI_H

#include <screen.h>
#include <index.h>
#include <stars_types.h>
#include <stars_persistence.h>

class AlmanacTest : public CalculationBase {
public:
    explicit  AlmanacTest() : CalculationBase("Test almanac") {}

    void display() override;

private:

    void compute_body(uint8_t body);
};


class AlmanacBase : public CalculationBase {
public:
    AlmanacBase() : CalculationBase("") {}

    void setBody(uint8_t b);

    void display() override;

protected:

    uint8_t body = 0;

    void computeBody();

};


class CheckStarFiles : public CalculationBase {
public:
    explicit CheckStarFiles()
        : CalculationBase("Check star files") {
    }

    void display() override;

};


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


class BodyChooser : public KeyboardListener {
public:
    explicit BodyChooser()
        : KeyboardListener("Choose Object") {
    }

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

protected:

    // Called on Enter with the first matching body; the default opens the almanac for it
    virtual void bodyChosen(uint8_t body);

private:

    lookup_seq input;
    index_result_t found;

    void draw();

};


// A BodyChooser for use in wizards: stores the choice and returns to the parent
class BodyInput : public BodyChooser {
public:
    void display() override;

    void notifyEsc() override;

    uint8_t body = SOLAR_INVALID;
    boolean set = false;

protected:
    void bodyChosen(uint8_t b) override;
};


// Menu style limb chooser: 1 lower, 2 center, 3 upper
class LimbInput : public KeyboardListener {
public:
    LimbInput() : KeyboardListener("") { }

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

    limb_t limb = LIMB_CENTER;
    boolean set = false;
};


// Sextant altitude, as dd.ddddddd or dd'mm.m' (the trailing ' is optional)
class AltitudeInput : public KeyboardListener {
public:
    AltitudeInput() : KeyboardListener("") { }

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

    double altitude = 0; // Radians
    boolean set = false;

private:
    void draw(bool invalid);
};


class ObservationWizard : public KeyboardListener {
public:
    ObservationWizard() : KeyboardListener("New") { }

    void setParent(KeyboardListener *p) override;

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

private:

    enum {
        BODY,
        BODY_ENTERED,
        LIMB_ENTERED,
        ALTITUDE_ENTERED
    } state = BODY;

    BodyInput bodyInput;
    LimbInput limbInput;
    AltitudeInput altitudeInput;

    // Kept here rather than on the stack, it holds a full almanac
    observation_t observation;
    char resultMessage[48] = {};

    void abort();
    void askAltitude();
    void process();

    // Runs the sight reduction and saves it; leaves the outcome in resultMessage
    void wrapProcess();
};


// One stored observation: body, entered altitude, azimuth if known, and the verdict of the last calculation.
// 1 or Esc goes back to the list, 0 deletes it: 0 sits at the far end of the keyboard from Esc and 1.
class ObservationDetail : public CalculationBase {
public:
    ObservationDetail() : CalculationBase("Observation") { }

    // The observation is not copied: it must stay in place while shown
    void setObservation(uint32_t number, const observation_t *shown);

    void display() override;

    bool notifyCharacter(char c) override;

protected:
    uint32_t number = 0;

    // The bottom line, and what 0 does: delete here
    virtual const char *prompt() const;
    virtual void act();

private:
    const observation_t *observation = nullptr;

    void remove();
    // Returns the message to show
    const char *wrapRemove();
};


// The observation detail opened from the plot: 0 excludes the observation instead of deleting it. It stays in the
// list for inspection, and out of every calculation until a reset.
class ExcludeObservationDetail : public ObservationDetail {
public:
    // Not copied, as for the detail; the state is changed in place when excluded
    void setObservation(uint32_t number, observation_t *shown);

protected:
    const char *prompt() const override;
    void act() override;

private:
    observation_t *excluded = nullptr;

    // Returns the message to show
    const char *wrapExclude();
};


// Lists stored observations by body name, a window of LIST_WINDOW at a time, numbered 1 to LIST_WINDOW on screen.
// ; moves the window up, . moves it down, a number opens that observation. Observations are read from SD as they are
// shown, never all at once. The window stays where it was when coming back to the list.
class ListObservations : public CalculationBase {
public:
    ListObservations() : CalculationBase("List") { }

    void display() override;

    bool notifyCharacter(char c) override;

    static constexpr uint32_t LIST_WINDOW = 6;

private:

    uint32_t first = 0; // Index of the observation at the top of the window

    // Kept here rather than on the stack, it holds a full almanac. Also the one shown by detail
    observation_t observation;
    ObservationDetail detail;

    void open(uint32_t index);

    void draw();
    void wrapDraw();
};


// Computes the intercepts of all observation pairs into a new intercept list, filters the inliers, and sets their
// mean as the calculated origin
class CalculateIntercepts : public CalculationBase {
public:
    CalculateIntercepts() : CalculationBase("Calculate") { }

    void display() override;

private:
    char resultMessage[128] = {};
    bool originSet = false;

    // Runs the calculation; leaves the outcome in resultMessage and originSet
    void wrapCalculate();
};


// Plots the last result of the result log: the final position in the centre, north up, the CEP50 and CEP75 circles
// and a bold 1 nm circle, and every pool intercept in white. CEP50 sets the scale, or the 1 nm circle if CEP50 is
// smaller. The 1 nm circle is golden for a legendary fix, grey otherwise; CEP50 green if the fix converged, red
// otherwise; CEP75 green unless the fix has a heavy tail.
// The plot fills the whole display, with N at the top. The arrow keys step through the observations of the result:
// the selected one's number shows in the lower left corner, and its intercepts in blue. Points off the screen are
// arrowheads at the edge. Enter opens the selected observation, from which back and exclude return to the plot, or
// with none selected shows the result as text. Any other key goes back to the menu.
class PlotResult : public CalculationBase {
public:
    PlotResult() : CalculationBase("Plot") { }

    void display() override;

    bool notifyCharacter(char c) override;
    void notifyEsc() override;
    void notifyTab() override;
    void notifyDel() override;
    void notifyEnter() override;

private:
    static constexpr int32_t NO_OBSERVATION = -1;

    result_entry_t result;
    char text[128] = {};
    int32_t selected = NO_OBSERVATION;  // Number in the observation list at the time of the result
    result_observation_t selectedObservation;
    // Set when the detail is opened, so that coming back to the plot keeps the selection
    bool keepSelection = false;

    // Kept here rather than on the stack, it holds a full almanac. The one shown by detail
    observation_t observation;
    ExcludeObservationDetail detail;

    void draw();
    // Returns a message if there is nothing to plot, or it could not be read
    const char *wrapPlot();
    void drawRings(int32_t centreX, int32_t centreY, double scale);
    const char *drawIntercepts(int32_t centreX, int32_t centreY, double scale, bool participating);
    void drawPoint(int32_t centreX, int32_t centreY, double x, double y, uint16_t colour);
    const char *readSelected();
    void drawLabels(int32_t width, int32_t height);
    void step(int32_t direction);
    void leave();
    void showText();
    void openSelected();
    // Returns a message if the observation cannot be shown
    const char *wrapOpenSelected();
};


class ClearObservations : public CalculationBase {
public:
    ClearObservations() : CalculationBase("Clear") { }

    void display() override;
};


// For testing: reduces every observation again from what was entered, geocentrically, as if just entered. The
// locations and verdicts of earlier calculations are gone, so the next Calculate starts from zero
class ResetObservations : public CalculationBase {
public:
    ResetObservations() : CalculationBase("Reset") { }

    void display() override;

private:
    // Kept here rather than on the stack, it holds a full almanac
    observation_t observation;

    // Returns whether the observation could be reduced and saved again
    bool reset(uint32_t number);
};


extern AlmanacBase almanac;

#endif //NAVIPUTER_STARS_UI_H
