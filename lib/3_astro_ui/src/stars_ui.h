//
// The screens of the astronomy: the almanac, the sights and their reduction, the fix and its plot, and the settings
// of the sight reduction. One source file per screen
//

#ifndef NAVIPUTER_STARS_UI_H
#define NAVIPUTER_STARS_UI_H

#include <screen.h>
#include <index.h>
#include <stars_types.h>
#include <result_log.h>
#include <eclipse_calendar.h>
#include <day_almanac.h>
#include <twilight_sky.h>
#include <lunar_distance.h>

/*
 * The Sun's glow on the twilight charts, the Twilight Sky and its planispheres: by the distance from the Sun in degrees,
 * yellow at 5 degrees above the horizon, through orange to black 30 degrees out; at night a hint of orange
 * (Screen::nightOrange). The distance may be stretched along the horizon
 */
constexpr float SUN_GLOW_REACH = 30;
uint16_t sun_glow_colour(float fromSun);

// A body in the plan, on the planispheres and the Twilight Sky: green, at night a clear orange, brighter than the glow
uint16_t planned_colour();

// The almanac of one body, until a key is pressed
class AlmanacView : public View {
public:
    AlmanacView() : View("Almanac") { }

    void setBody(uint8_t b);

protected:
    void enter() override;

private:
    uint8_t body = 0;

    void computeBody();
};


/*
 * Ortho > Plan > Twilight Sky: the sky at sunset on the device's date for anyone whose Sun sets, without a position;
 * an overview of the night ahead, for planning sights in an emergency. The whole display, the sky in orange peels
 * (twilight_sky_ui.cpp): a block along the sunset zeniths, south left, capped by the planispheres at their ends, east
 * up, the Sun's side glowing. The stars and planets of the catalogue, the asterisms, and the Moon's path through the
 * date from 0h UTC, a dot every 6 hours. The arrow keys walk the asterisms, the one walked to bright and named in place
 * of the date; - and = go back and on by sunrises and sunsets in turn, the sunrise's chart the sunset's mirrored, the
 * Sun at the top; 1 to 9 open the planisphere of that sunset or sunrise, from the southern end to the northern. Esc
 * lets go of the asterism, then leaves; other keys do nothing
 */
class TwilightSky : public View {
public:
    TwilightSky() : View("Twilight Sky") { }

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyEnter() override { }

    void notifyTab() override { }

    void notifyDel() override { }

    // Back from a sunset's or sunrise's planisphere: the next one if a digit was pressed there, else the chart as it
    // was
    void resume() override;

protected:
    void enter() override;

    void released() override;

private:
    uint32_t julianDay = 0;
    bool computed = false;
    bool sunrise = false;       // The date's sunrise, or its sunset
    int32_t selected = -1;      // The asterism walked to, -1 for none

    void compute();
    void draw();

    // The arrows: the next asterism that way, if there is one
    void select(int32_t across, int32_t down);

    // A digit: the planisphere of that sunset or sunrise
    void openPlanisphere(uint8_t digit);
};


/*
 * Ortho > Almanac > Day: the day at the origin that holds the device's time, midnight to midnight by the Sun, as a
 * line: its states in colours, night to day, the Sun's and the Moon's risings, passages and settings drawn over it. A
 * mark under the line at one event, or at a twilight's beginning; its name and time, UTC, under it. The arrows move
 * the mark, stopping at the day's ends; - and = go a day back and on. 1 plans the sights at the mark's
 * time, at the origin; Enter or 2 shows its details, if it has any: a rising's or setting's azimuth, a passage's
 * sextant altitude, the Moon's phase. Esc leaves. On the details, Esc, Enter or 2 go back to the line, 1 plans. Other
 * keys do nothing
 */
class DayAlmanacView : public View {
public:
    DayAlmanacView() : View("Day") { }

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyEnter() override;

    void notifyTab() override { }

    void notifyDel() override { }

    void resume() override;

protected:
    void enter() override;

private:
    uint32_t julianDay = 0;     // The date's Julian day number
    position_coords place;
    day_almanac_t day;
    bool computed = false;
    day_entry_t entries[DAY_ENTRIES];
    uint8_t entryCount = 0;
    uint8_t stops[DAY_ENTRIES];         // The entries the mark can stand at
    uint8_t stopCount = 0;
    uint8_t stop = 0;                   // Where the mark stands, of the stops
    bool showingDetails = false;

    void compute();
    void markAt(double julianDate);
    void stepDay(int8_t step, double julianDate);
    void showDetails();
    void draw();
    void drawDetails();
    void plan();
};


// Finds a body by name as it is typed; Tab completes as far as the names agree. Enter takes the first match
class BodyChooser : public Page {
public:
    bool takesTyping() const override { return true; }

    explicit BodyChooser(const char *n) : Page(n) { }

    bool notifyCharacter(char c) override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

protected:
    void enter() override;

    // Called on Enter with the first matching body
    virtual void bodyChosen(uint8_t body) = 0;

    // Shown in place of the list until a key is pressed, such as the sight just saved; none if empty. A letter starts
    // the search, any other key but Esc shows the list
    const char *idleText = "";

private:

    lookup_seq input;
    index_result_t found;

    // The idle text is on the screen, no key pressed yet
    bool idle = false;

    void draw();

    // The idle text put away for the list; true if it was shown, and the key that did it does nothing else
    bool leaveIdle();

};


// Chooses a body, and shows its almanac
class AlmanacChooser : public BodyChooser {
public:
    AlmanacChooser() : BodyChooser("Choose Object") { }

protected:
    void bodyChosen(uint8_t body) override;

private:
    AlmanacView almanac;
};


// A BodyChooser for use in wizards: stores the choice and returns to the parent
class BodyInput : public BodyChooser {
public:
    BodyInput() : BodyChooser("") { }

    void notifyEsc() override;

    // Set before opening: shown until a letter is typed; empty shows the bodies
    void showUntilTyped(const char *text) { idleText = text; }

    uint8_t body = SOLAR_INVALID;
    bool set = false;

protected:
    void enter() override;

    void bodyChosen(uint8_t b) override;
};


// The observed limb, a choice: 1 lower, 2 center, 3 upper
class LimbInput : public ChoiceInput {
public:
    LimbInput();

    bool notifyCharacter(char c) override;

    limb_t limb = LIMB_CENTER;
};


// Sextant altitude, as parse_altitude reads it. Not an altitude asks again
class AltitudeInput : public InputBase {
public:
    bool takesTyping() const override { return true; }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    double altitude = 0; // Radians

    // As typed, for showing it back
    char typed[INPUT_MAX_LENGTH + 1] = {};

    // Set before opening: lines shown above the question, such as the body and the time; empty for none
    const char *context = "";

    // What is asked: the altitude, or another sextant angle, as a lunar distance
    const char *label = "Sextant altitude";

    // Degrees: past a sextant's arc, as the sight reduction takes it; up to 360 for a reading on the horizon
    double highest = 120;

protected:
    void enter() override;

    void printQuestion() override;

private:
    // Set when the last entry was not an altitude, and the question says so
    bool invalid = false;
};


/*
 * Sights one after another: the body, the limb for the Sun and the Moon, the time, and the altitude; then the sight
 * is reduced and stored, and the next body is asked for, with the sight just saved shown until a letter is typed. The
 * time is typed against the last one set, its digits repeated with /; more than twelve hours before it is taken as
 * the next date, past midnight UTC. Esc at any step goes back to the menu. A sight that cannot be reduced or saved
 * stops on a message.
 * A subclass may give the bodies itself, in askBody, and make the inputs skippable: X then goes on to the next body
 */
class ObservationWizard : public WizardBase {
public:
    explicit ObservationWizard(const char *n = "New") : WizardBase(n) { }

    void resume() override;

protected:
    void enter() override;

    // The input opened last
    enum {
        BODY_ASKED,
        LIMB_ASKED,
        TIME_ASKED,
        ALTITUDE_ASKED
    } state = BODY_ASKED;

    LimbInput limbInput;
    TimeInput timeInput{"UTC time of sight"};
    AltitudeInput altitudeInput;

    // A line above the body on every input, such as the place in a plan; empty for none
    char stepText[40] = {};

    // The next body: asked for here, after each sight saved or skipped
    virtual void askBody();

    // A sight saved, and a body skipped with X: unless overridden, the next body
    virtual void sightSaved() { askBody(); }
    virtual void bodySkipped() { askBody(); }

    // The body is known: the limb for the Sun and the Moon, then the time
    void bodyTaken(uint8_t taken);

private:
    BodyInput bodyInput;
    uint8_t body = SOLAR_INVALID;

    // Kept here rather than on the stack, it holds a full almanac
    observation_t observation;
    char resultMessage[128] = {};

    // The body and its limb; the step and the body, above the limb; the step, the body and its limb, above the time;
    // with the date and time, above the altitude; the sight saved, in place of the bodies
    char bodyText[40] = {};
    char limbText[64] = {};
    char timeText[72] = {};
    char sightText[128] = {};
    char savedText[128] = {};

    void askTime();
    void askAltitude();
    void process();

    // Runs the sight reduction and saves it; leaves the outcome in resultMessage, or the sight in savedText
    bool wrapProcess();
};


/*
 * Ortho > Plan > New: a new observation plan, replacing the old (observation_plan.h). First what it is for: now at the
 * origin, which Enter takes; another date, time and place, the place the origin, the destination, the fix or a
 * waypoint found; or neither, bodies only. Then the bodies, one after another until Esc, each written as it is chosen
 * and shown, with a time and place, with its altitude and azimuth there and then. Esc at any step goes to the menu
 */
class PlanWizard : public WizardBase {
public:
    PlanWizard() : WizardBase("New") { }

    void resume() override;

    // Opened for now, at the origin, without asking: straight on to the bodies
    void openHereAndNow(Page *returnTo);

protected:
    void enter() override;

private:
    enum {
        SITUATION_ASKED,
        SITUATION_AGAIN,    // After a message that the place is not set: the situation asked again
        DATE_ASKED,
        TIME_ASKED,
        PLACE_ASKED,
        PLACE_AGAIN,
        WAYPOINT_ASKED,
        BODY_ASKED
    } state = SITUATION_ASKED;

    ChoiceInput situationInput;
    DateInput dateInput{"Date of the sights"};
    TimeInput timeInput{"UTC time of sights"};
    ChoiceInput placeInput;
    BodyInput bodyInput;

    plan_situation_t situation;
    char idleText[128] = {};
    bool hereAndNow = false;

    void askSituation();
    void askPlace();
    void askBody();

    // The situation's place from the origin, the destination or the fix; false if that is not set
    bool placeFrom(plan_place_t place);

    // The plan made for the situation, and the first body asked for
    void start();
    void addBody();
};

// Now, at the origin: the device time and the origin as a plan's situation; false if the origin is not set
bool situation_here_and_now(plan_situation_t *situation);

// The lunar pairs kept: more than fill the screen twice, and each a bit of the plan's marks
constexpr uint32_t LUNAR_PAIR_CAPACITY = 16;

// Seconds of time in 0.1' of a lunar distance changing at rate, radians a second
double lunar_tenth_worth(double rate);

// The pairs in the lunar plan, a bit each by their places, where the plan is of the situation's place
uint32_t lunar_plan_marks(const plan_situation_t &situation, const lunar_pair_t *pairs, uint32_t count);

// A pair put into the lunar plan, or taken out: the plan made at the first pair, for the situation, one of another
// place replaced; false if it could not be written
bool lunar_plan_change(const plan_situation_t &situation, const lunar_pair_t &pair, bool inPlan);

// An azimuth in radians, in whole degrees, 0 to 359: 359.5 is 0, not 360
double whole_azimuth(double azimuth);

// Ortho > Plan > Show: the plan, its time and place above, then each body with its altitude and azimuth in whole
// degrees; the arrows scroll a line, - and = a page
class ShowPlan : public View {
public:
    ShowPlan() : View("Show") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    uint32_t first = 0;     // The body at the top of the page

    void draw();
    void wrapDraw();
};

// Ortho > Plan > Sky: the bodies above the horizon at the plan's time and place, by azimuth, with their sextant
// altitude and azimuth in whole degrees; the arrows scroll a line, - and = a page. The first of the ways to show the
// sky
class SkyList : public View {
public:
    SkyList() : View("Sky") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

    void released() override;

private:
    uint32_t first = 0;     // The body at the top of the page
    uint32_t count = 0;
    plan_situation_t situation;
    // Some 3 KB, from the heap while the page is open: made on entering, turned through after
    std::unique_ptr<planned_body_t[]> skyBodies;

    void draw();
};

/*
 * The time found from a lunar distance (info/timekeeping.md, "Lunar distances"): the time, the watch's error, and what
 * the time is worth: the seconds in 0.1' of the distance and in 10 nm of the place. Enter sets the device's Now to the
 * time found; the watch itself is the navigator's to set. . turns to the GHA and declination of both at that time, the
 * altitudes, the semidiameter, the reading and the index correction, for the work by hand, ; back. Esc leaves
 */
class LunarTimeView : public View {
public:
    LunarTimeView() : View("Lunar time") { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    uint8_t body = SOLAR_INVALID;
    double watch = 0;           // Julian date, UTC, by the watch
    double reading = 0;         // Radians, the sextant's, as typed
    double indexCorrection = 0; // Radians, added to it
    lunar_time_t found;

protected:
    void enter() override;

private:
    bool almanacShown = false;
    bool nowSet = false;

    void draw();
    void drawTime();
    void drawAlmanac();
};

/*
 * Ortho > Time > Lunar distance: the time from the sextant's distance between the Moon's bright limb and a body, a star,
 * a planet or the Sun's near limb. The place is the origin, asked as the plan asks it only when there is none; then the
 * body; the time by the watch, against Now, Enter taking Now; the distance, with the limb to measure to above it, near
 * or far, as the device finds it, and the distance expected. The index correction of the settings is added to it. Then
 * the time found (LunarTimeView). Every distance taken is written to the time log, with what came of it. Esc at any
 * step goes back to the menu
 */
class LunarDistanceWizard : public WizardBase {
public:
    explicit LunarDistanceWizard(const char *n = "Lunar distance") : WizardBase(n) { }

    void resume() override;

protected:
    void enter() override;

    // The body asked for; a subclass gives the next of its plan instead, or leaves after the last
    virtual void askBody();

    // After the time found or a refusal: the menu; a subclass goes on to the next pair
    virtual void solvedDone();

    // A subclass's step text, before the pair on each question: where the pair is in its plan
    char stepText[16] = {};

    TimeInput timeInput{"UTC by the watch"};
    AltitudeInput distanceInput;

    position_coords position;
    plan_place_t placeSource = PLAN_PLACE_NONE;
    char placeName[FILE_STRING_LENGTH + 1] = {};
    uint8_t body = SOLAR_INVALID;

    // The body chosen or given: the Moon refused, else on to the time
    void bodyTaken(uint8_t taken);

    // Whether X skipped the time or the distance, for a subclass: on to the next pair
    virtual void skipped();

private:
    enum {
        PLACE_ASKED,
        PLACE_AGAIN,
        WAYPOINT_ASKED,
        BODY_ASKED,
        BODY_AGAIN,         // After a message that the Moon is no pair for itself
        TIME_ASKED,
        DISTANCE_ASKED,
        SOLVED
    } state = PLACE_ASKED;

    ChoiceInput placeInput;
    BodyInput bodyInput;
    LunarTimeView timeView;

    double watch = 0;
    timepoint_t watchTime;
    char timeText[96] = {};
    char distanceText[128] = {};
    char failureText[96] = {};

    void askPlace();
    bool placeFrom(uint32_t chosen);
    void askTime();
    void askDistance();
    void solve();
    void logSight(const lunar_time_t &found, double measured);
};

/*
 * Ortho > Time > Lunar execute: the pairs of the lunar plan, in their order, from the plan's place: for each the time by
 * the watch and the distance, the pair's place in the plan before it; X skips the pair.
 * After each, the time found, Esc on to the next. After the last, back to the menu
 */
class LunarExecute : public LunarDistanceWizard {
public:
    LunarExecute() : LunarDistanceWizard("Lunar execute") { }

protected:
    void enter() override;

    void askBody() override;

    void solvedDone() override;

    void skipped() override;

private:
    uint32_t next = 0;
    uint32_t count = 0;
};

/*
 * Ortho > Time > Lunar plan: the bodies worth a lunar distance now, at the origin, the fastest first: the distance
 * from 20 to 110 degrees, both above 10, the contact well clear of the horns; listed as they are found. Each with its
 * distance, the Moon's limb to measure to, N near or F far, and the seconds 0.1' of the distance is worth; + marks the
 * pairs of the lunar plan. The arrows move the mark ▶, - and = a page; Enter puts the pair marked into the plan, or
 * takes it out. The plan is made at the first pair put in, for now at the origin, a plan of another place replaced
 */
class LunarPlanView : public View {
public:
    LunarPlanView() : View("Lunar plan") { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    // The pairs as they are found, drawn: for list_lunar_pairs
    void drawFound(const lunar_pair_t *found, uint32_t total);

protected:
    void enter() override;

    void released() override;

private:
    uint32_t first = 0;
    uint32_t cursor = 0;
    uint32_t count = 0;
    plan_situation_t situation;
    std::unique_ptr<lunar_pair_t[]> pairs;
    uint32_t planned = 0;           // Bits by the pairs' places: in the plan
    char notice[24] = {};           // A line under the heading, as when the plan could not be written

    void readPlanned();
    bool toggle(const lunar_pair_t &pair, bool inPlan);
    void draw();
    void drawLines(const lunar_pair_t *list, uint32_t total, bool searching);
};

/*
 * One eclipse of a moon of Jupiter's, on the whole display: the moon and what it does, the date and time, and the
 * planet with its moons beside it, as the map of the calendar has them, east to the left as the sky is seen with
 * north up. The moon eclipsed is green: full, over an arrow down, when it goes out; a ring, over an arrow up, where it
 * will come back. Any key goes back
 */
class EclipseView : public View {
public:
    EclipseView() : View("Eclipse") { }

    eclipse_t eclipse;      // Set before opening

protected:
    void enter() override;

    void leaveView() override;
};


// Under the heading
constexpr uint8_t ECLIPSE_LINES = SCREEN_LINES - 1;

/*
 * Ortho > Time > Jupiter's moons: the eclipses from the device's time on, the one to come marked. The arrow keys move
 * the mark, on to later ones and back to earlier, - and = a screen of them; Enter shows the one marked; other keys
 * nothing, Esc leaves
 */
// Time > Watch rate: the watch's rate and error, fitted to the lunar distances' times found (the user, 2026-12-27)
class WatchRateView : public View {
public:
    WatchRateView() : View("Watch rate") { }

protected:
    void enter() override;
};


class EclipseList : public View {
public:
    EclipseList() : View("Jupiter's moons") { }

    void resume() override;

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

protected:
    void enter() override;

private:
    eclipse_t shown[ECLIPSE_LINES];
    uint8_t count = 0;
    uint8_t marked = 0;
    char text[64] = {};
    EclipseView view;

    void stepOn();
    void stepBack();
    void draw();
};

/*
 * Ortho > Plan > Planisphere: the sky at the plan's time and place; without a plan, one is made for now at the
 * origin, as Plan > New does on Enter, also for one that could not be read and was deleted. A plan without a time
 * and place cannot be drawn, and it is said so.
 * The zenith at the centre and the horizon the outer circle, the full height of the display, north up and east to the
 * left as the sky is seen overhead. Altitude falls off evenly with the distance from the centre. A dark red ring for 0
 * to 5 degrees, grey circles at 0 and 45; stars white crosses, the Sun a filled circle, the Moon an empty one, the
 * planets filled squares; those in the plan green. N, E, S and W inside the rings. Each body is drawn as it is
 * placed. Then one body is marked, outlined in blue, its name written upright at the right, a long one running off
 * the bottom: the arrow keys move the mark across the screen to the nearest body that way, stopping at the edge; q
 * zooms in to the marked body's slice, w out. Enter puts the marked body in the plan, or takes it out. Other keys do
 * nothing; Esc leaves.
 *
 * Executing (Plan > Execute, as the navigator chose in Settings): the bodies of the plan blue, observed green,
 * skipped red; the mark white, the arrows moving it among the planned bodies alone, and - and = through them in the
 * plan's order. Enter takes a sight of the marked body: the limb for the Sun and the Moon, the time and the altitude,
 * its place in the plan and its planned altitude and azimuth above; X there, or here, skips it. Back here the mark moves on to the next body
 * neither observed nor skipped. A planned body below the horizon is skipped. When every one is observed or skipped,
 * the planisphere leaves done(), for Calculate; Esc leaves without
 */
class SkyPlanisphere : public View {
public:
    explicit SkyPlanisphere(const bool executing = false, const bool given = false)
        : View("Planisphere"), executing(executing), given(given) { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    /*
     * A sunset's or sunrise's sky, from the Twilight Sky: the situation given, under the heading; the arrows and q as
     * always, Enter the marked body into a bodies-only plan or out of it, Tab and Del nothing, Esc back. A digit 1 to 9
     * leaves with it chosen, for the next one to be shown
     */
    void openGiven(Page *returnTo, const plan_situation_t &situation, const char *heading);

    // The digit pressed to leave a given sky, 0 if none
    uint8_t chosen() const { return choice; }

    // Back from a sight
    void resume() override;

    // Executing: every planned body observed or skipped
    bool done() const { return finished; }

protected:
    void enter() override;

    // Back to the usual layout, and leaves
    void leaveView() override;

    void released() override;

private:
    const bool executing;
    const bool given;
    plan_situation_t situation;
    char givenHeading[24] = {};
    uint8_t choice = 0;
    // The bodies above the horizon, by azimuth: some 3 KB, from the heap while the page is open
    std::unique_ptr<planned_body_t[]> skyBodies;
    uint32_t count = 0;         // The bodies above the horizon
    uint32_t marked = 0;        // Their index in the list, by azimuth
    bool finished = false;

    // A sight of one body of the plan, back here when it is saved, skipped, or Esc is pressed
    class Sight : public ObservationWizard {
    public:
        Sight() : ObservationWizard("Sight") { }

        enum { NOTHING, TAKEN, SKIPPED } outcome = NOTHING;

        // Set before opening: the body, as placed, and the line above it
        planned_body_t body;
        char step[40] = {};

    protected:
        void enter() override;
        void askBody() override { leave(); }
        void sightSaved() override;
        void bodySkipped() override;
    };

    Sight sight;

    // A sunset's or sunrise's sky: a plan for a time and place, with bodies, replaced by a bodies-only plan only if 0
    // answers the question; the body Enter was pressed on then put in it
    YesNoInput replaceInput;
    char replaceText[96] = {};
    bool replaceAsked = false;
    uint8_t replaceBody = 0;

    /*
     * Which bodies are in the plan, read from it; executing, also their order. The plan's situation becomes the one
     * drawn, but for a sunset's or sunrise's sky, which keeps its own and shows a bodies-only plan only
     */
    void readPlanned();

    // The body into the plan, or out of it, and what the plan then holds read back and shown
    void togglePlanned(uint8_t body);

    // A sunset's or sunrise's sky: Enter puts the body in a bodies-only plan, or takes it out; one made if there is
    // none, or only an empty one for a time and place; one for a time and place with bodies replaced after a question
    void toggleBodiesOnly(uint8_t body);

    // A new plan without a time and place, replacing the old; false, logged, if it could not be made
    static bool makeBodiesOnlyPlan();

    // The situation to draw: a sunset's or sunrise's as given, else the plan's, one made if there is none. False, said
    // on a message, if there is none
    bool takeSituation();

    // Above the sky: the plan's time, or the given heading; zoomed, the slice
    void printHeading(bool sliced, uint8_t slice);

    // A plan for now, at the origin; false, said on a message, if it could not be made
    bool makePlan();

    // Executing: the planned bodies below the horizon skipped, and the first left marked; done if none is left
    void startExecuting();

    // Executing: the mark on the next planned body above the horizon, step 1 on or -1 back in the plan's order, around;
    // only one wanting a sight if waiting. False if there is none
    bool markNextPlanned(int32_t step, bool waiting);

    // Executing: the mark back or on in the plan's order, and on a body's entry
    void markInPlanOrder(int32_t step);
    void markEntryOf(uint8_t body);

    // Executing: the marked body skipped, or taken, and the mark on to the next waiting; when none is left, done
    void handled(bool taken);

    // The sky from the list, the mark and its name
    void draw();
};

// Ortho > Plan > Clear: the plan deleted
class ClearPlan : public GuardedAction {
public:
    ClearPlan() : GuardedAction("Clear") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


// One stored observation: body, entered altitude, azimuth if known, and the verdict of the last calculation.
// 1 deletes it, after the question, which 0 answers; Esc goes back to the list
class ObservationDetail : public View {
public:
    ObservationDetail() : View("Observation") { }

    // The observation is not copied: it must stay in place while shown
    void setObservation(uint32_t number, const observation_t *shown);

    bool notifyCharacter(char c) override;

    void resume() override;

protected:
    void enter() override;

    uint32_t number = 0;

    // What 1 does, the word for it, and doing it: delete here
    virtual const char *verb() const { return "Delete"; }
    virtual void act();

private:
    const observation_t *observation = nullptr;

    YesNoInput confirm;
    char question[48] = {};
    bool confirming = false;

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
    const char *verb() const override { return "Exclude"; }
    void act() override;

private:
    observation_t *excluded = nullptr;

    // Returns the message to show
    const char *wrapExclude();
};


// Lists stored observations by body name, a window of LIST_WINDOW at a time, numbered 1 to LIST_WINDOW on screen.
// The arrows scroll a line, - and = a page, a number opens that observation. Observations are read from SD as they are
// shown, never all at once. The window stays where it was when coming back to the list.
class ListObservations : public View {
public:
    ListObservations() : View("List") { }

    bool notifyCharacter(char c) override;

    static constexpr uint32_t LIST_WINDOW = SCREEN_LINES;

protected:
    void enter() override;

private:

    uint32_t first = 0; // Index of the observation at the top of the window

    // Kept here rather than on the stack, it holds a full almanac. Also the one shown by detail
    observation_t observation;
    ObservationDetail detail;

    void open(uint32_t index);

    void draw();
    void wrapDraw();
};


/*
 * The text of a result with a fix: outcome, sights used, CEP50 and CEP75, and for a converged fix a label for the
 * verdict, so that it does not rest on colour alone. Shown by Calculate and by Plot on Enter.
 */
void describe_fix(const fix_result_t &fix, char *text, size_t size);

// Of a fix not converging (DIVERGED): what it means, and what to do
void describe_divergence(char *text, size_t size);

// Of no fix (NO_FIX): too few sights, or why no pair of them cut, and what to do
void describe_no_fix(const fix_result_t &fix, char *text, size_t size);

// The warning of a fix with the Moon off the stars (MOON_OFF)
void describe_moon(const fix_result_t &fix, char *text, size_t size);

// The text of the run: a running fix with its time, course, speed and run, or a stationary one. Shown by Plot after
// the fix, so that a running fix is never silent
void describe_run(const fix_result_t &fix, char *text, size_t size);


// Computes the intercepts of all observation pairs into a new intercept list, filters the inliers, and sets their
// mean as the calculated origin
class CalculateIntercepts : public CalculationBase {
public:
    CalculateIntercepts() : CalculationBase("Calculate") { }

    // Only the result with a fix returns here. A fix not converging: what that means, then the choice of taking the
    // estimate as FIX anyway, by a key that says so, and only then the question, 0 taking it (info/menus.md, section
    // 6: the key that starts a dangerous action names it, so that a reflexive 0 never takes a fix that is none). Then the warning of the Moon off the stars, if it is, then the run, as Plot shows it,
    // and from that the menu
    void resume() override;

    // Before opening: an emergency fix from these two sights alone, numbers in the observation list, the body on the
    // left hand first (calculate_two_sight_fix); given false, every sight, as Calculate
    void setHand(bool given, uint32_t left = 0, uint32_t right = 0);

protected:
    void enter() override;

private:
    fix_result_t result;
    char resultMessage[MESSAGE_LENGTH] = {};
    bool fixFound = false;    // The calculation gave a position, kept as FIX
    bool moonToShow = false;  // The warning of the Moon is still to be shown
    bool divergenceToShow = false;  // What not converging means is still to be shown
    bool keepToAsk = false;   // Whether to keep a diverged estimate as FIX is still to be offered
    bool offering = false;    // Back from that choice
    bool asking = false;      // Back from the question after it
    ChoiceInput keepChoice;
    YesNoInput keepQuestion;
    bool handGiven = false;   // Two sights, the left and the right
    uint32_t leftSight = 0;
    uint32_t rightSight = 0;

    // After the question: the estimate kept as FIX if 0 answered it, and what became of it shown
    void keepEstimate();

    // Runs the calculation; leaves the outcome in resultMessage and fixFound
    void wrapCalculate();
};


/*
 * Observations > Two-sight fix: the emergency fix, with no position to start from and only two sights. Of the two
 * points where their circles cross, the one the navigator stands at has the first body on the left hand and the
 * second on the right, facing between them; so the navigator says which was on the left, and the fix is that point
 * alone (calculate_two_sight_fix). The two latest sights of the list are taken, the earlier listed first; then the
 * result as Calculate shows it
 */
class TwoSightFix : public View {
public:
    TwoSightFix() : View("Two-sight fix") { }

    void resume() override;

protected:
    void enter() override;

private:
    // Kept here rather than on the stack, it holds a full almanac
    observation_t observation;
    ChoiceInput sideInput;
    CalculateIntercepts calculate;
    bool asked = false;

    // The two latest sights, the earlier first: their numbers in the list, and their lines for the question
    uint32_t numbers[2] = {};
    double times[2] = {};
    char lines[2][24] = {};
    const char *choices[2] = { lines[0], lines[1] };
    char contextText[32] = {};

    // The sights that can be used counted, and the two latest found; false if the list could not be read
    bool wrapFindLatest(uint32_t *count);
};


// Plots the last result of the result log: the final position in the centre, north up, the CEP50 and CEP75 circles
// and a bold 5 nm circle, and every pool intercept in white. CEP50 sets the scale, or the 5 nm circle if CEP50 is
// smaller. The 5 nm circle is golden for a legendary fix, grey otherwise; CEP50 green if the fix converged, red
// otherwise; CEP75 green unless the fix has a heavy tail.
// The plot fills the whole display, with N at the top. The arrow keys step through the observations of the result:
// the selected one's number shows in the lower left corner, and its intercepts in blue. Points off the screen are
// arrowheads at the edge. Enter opens the selected observation, from which back and exclude return to the plot, or
// with none selected shows the result as text. Other keys do nothing; Esc goes back to the menu.
/*
 * The sight selected on the Plot as the calculation reduced it at the fix, from the result log, for checking by hand:
 * the GHA and declination, the observed altitude, the azimuth, and the residual. 1 opens the observation as it is in
 * the list now, where it can be excluded
 */
class SightReductionView : public View {
public:
    SightReductionView() : View("Reduction") { }

    // Not copied: it must stay in place while shown
    void setSight(const result_observation_t *shown);

    bool notifyCharacter(char c) override;

    // Left by 1: the plot opens the observation
    bool observationWanted = false;

protected:
    void enter() override;

private:
    const result_observation_t *sight = nullptr;
};


class PlotResult : public View {
public:
    PlotResult() : View("Plot") { }

    bool notifyCharacter(char c) override;
    void notifyEnter() override;

    // After the text of the fix, the text of the run; after the detail, the plot
    void resume() override;

protected:
    void enter() override;

    // Back to the usual layout, and leaves
    void leaveView() override;

private:
    static constexpr int32_t NO_OBSERVATION = -1;

    result_entry_t result;
    char text[128] = {};
    // The text of the fix is shown: the text of the run comes next
    bool fixShown = false;
    int32_t selected = NO_OBSERVATION;  // Number in the observation list at the time of the result
    result_observation_t selectedObservation;
    // Set when the detail is opened, so that coming back to the plot keeps the selection
    bool keepSelection = false;

    // Kept here rather than on the stack, it holds a full almanac. The one shown by detail
    observation_t observation;
    ExcludeObservationDetail detail;
    SightReductionView reduction;

    void draw();
    // Returns a message if there is nothing to plot, or it could not be read
    const char *wrapPlot();
    void drawRun(int32_t centreX, int32_t centreY, double scale);
    void drawRings(int32_t centreX, int32_t centreY, double scale);
    const char *drawIntercepts(int32_t centreX, int32_t centreY, double scale, bool participating);
    void drawPoint(int32_t centreX, int32_t centreY, double x, double y, uint16_t colour);
    const char *readSelected();
    void drawLabels(int32_t width, int32_t height);
    void step(int32_t direction);
    void showText();
    void openSelected();
    // Returns a message if the observation cannot be shown
    const char *wrapOpenSelected();
};


/*
 * Ortho > Plan > Execute: the sights of the plan, its bodies in their order; on the planisphere instead, where the
 * navigator chose it in Settings and the plan has its time and place (SkyPlanisphere, executing). Observations in the list are offered
 * for deletion first, 1 yes, 0 no. The device time is set to the plan's, if it has one, for the first time asked.
 * Then for each body the limb for the Sun and the Moon, the time and the altitude, the body named on each, under its
 * place in the plan and, if the plan has its situation, the altitude and azimuth planned, so that the origin need
 * not be set; X skips the body. Each sight is saved as it is taken, so Esc ends with the ones taken kept. After the
 * last body, Calculate runs
 */
class ExecutePlan : public ObservationWizard {
public:
    ExecutePlan() : ObservationWizard("Execute") { }

    void resume() override;

protected:
    void enter() override;

    // The next body of the plan; after the last, Calculate
    void askBody() override;

private:
    YesNoInput deleteInput;
    bool deleteAsked = false;   // The deletion question is open, the sights not begun

    // The planisphere, executing, where the navigator chose it and the plan has its time and place
    SkyPlanisphere sky{true};
    bool skyOpen = false;

    CalculateIntercepts calculate;
    uint32_t next = 0;          // The index in the plan of the next body
    uint32_t count = 0;
    char deleteText[64] = {};

    // The plan's time set, and the first body
    void begin();

    // False if the plan could not be opened. The next body that can be read, from next on, and next then follows it;
    // SOLAR_INVALID after the last. Bodies that cannot be read are stepped over
    bool wrapNextBody(planned_body_t *planned);
};


// Deletes the observations, and the intercepts and fixes made from them; false if any could not be deleted
bool clear_observation_lists();


class ClearObservations : public GuardedAction {
public:
    ClearObservations() : GuardedAction("Clear") { }

protected:
    bool ask(char *text, size_t size) override;

    void act() override;
};


// For testing: reduces every observation again from what was entered, geocentrically, as if just entered. The
// locations and verdicts of earlier calculations are gone, so the next Calculate starts from zero
class ResetObservations : public GuardedAction {
public:
    ResetObservations() : GuardedAction("Reset") { }

protected:
    bool ask(char *text, size_t size) override;

    const char *verb() const override { return "Reset"; }

    void act() override;

private:
    // Kept here rather than on the stack, it holds a full almanac
    observation_t observation;

    // Returns whether the observation could be reduced and saved again
    bool reset(uint32_t number);
};


// Settings of the sight reduction, kept in the persistence record

// Height of eye in meters, taken into each new observation
class HeightOfEyeWizard : public ScalarWizard {
public:
    HeightOfEyeWizard() : ScalarWizard("Height of eye") { }

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    double lowest() const override { return 0; }
    double highest() const override { return 20000; }

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;
};


/*
 * Ortho > Settings > Index error: the sextant's reading with the horizon seen straight, both images one, as typed:
 * near 0, as 0'02.0, or just under 360, as 359'58.0, which is 2' less than 0. The device works out the index
 * correction, the reading turned over, and adds it to every sextant reading after: the altitudes and the lunar
 * distances. Nothing to remember about which way it goes. The setting is shown first, Esc keeps it
 */
class IndexErrorWizard : public WizardBase {
public:
    IndexErrorWizard() : WizardBase("Index error") { }

    void resume() override;

protected:
    void enter() override;

private:
    AltitudeInput readingInput;
    char currentText[96] = {};
};

// The index correction as the navigator reads it: what the sextant reads on the horizon, and what is added
void describe_index_correction(char *text, size_t size, double correction);

// How Plan > Execute shows the plan: 1 the list, 2 the planisphere; kept at once. Other keys nothing, Esc leaves
class PlanViewChoice : public View {
public:
    PlanViewChoice() : View("Plan display") { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    void draw();
};


// CEP75 / CEP50 above which a fix has a heavy tail; to be calibrated
class ShapeRatioWizard : public ScalarWizard {
public:
    ShapeRatioWizard() : ScalarWizard("Shape ratio") { }

protected:
    void printQuestion() override;

    bool current(double *value) const override;

    double lowest() const override { return 1; }
    double highest() const override { return 10; }

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;
};


#endif //NAVIPUTER_STARS_UI_H
