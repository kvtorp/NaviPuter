//
// The user interface: pages on the display, the keyboard, and the text that passes between them
//

#ifndef NAVIPUTER_SCREEN_H
#define NAVIPUTER_SCREEN_H

#include <Arduino.h>
#include <M5GFX.h>
#include <basic_types.h>
#include <logging.h>
#include <memory>
#include <new>

/*
 * A page is opened with open(returnTo): it takes the keys, with an empty prompt, and starts afresh in enter(). When it
 * is done, it leaves, and the page it returns to resumes. A page that opens pages of its own, as a wizard opens its
 * inputs, is resumed when each of them leaves, and carries on from there.
 *
 * Pages are allocated once, and reused every time they are opened.
 */

// The message of a page that finds no memory for what it shows
constexpr const char *NO_MEMORY_TEXT = "NOT enough memory";

// Whether held: if not, logged with the bytes asked for
bool page_memory_held(bool held, const char *page, size_t bytes);

/*
 * A page's buffer from the heap, for what is too large to keep for good: taken on the first use while the page is open,
 * and given back by the page's released(), so that only the pages open hold theirs (2026-12-17). False, logged,
 * when the heap has no room
 */
template<typename T> bool hold_page_memory(std::unique_ptr<T> &held, const char *page) {
    if (!held) {
        held.reset(new (std::nothrow) T());
    }

    return page_memory_held(held != nullptr, page, sizeof(T));
}

// The same, for count of them
template<typename T> bool hold_page_memory(std::unique_ptr<T[]> &held, const size_t count, const char *page) {
    if (!held) {
        held.reset(new (std::nothrow) T[count]);
    }

    return page_memory_held(held != nullptr, page, count * sizeof(T));
}

class Page {
public:
    explicit Page(const char *n) : name(n) { }

    virtual ~Page() = default;

    // The name in a menu
    const char *const name;

    // Takes the keys and starts afresh; leaving returns to returnTo
    void open(Page *returnTo);

    // A page opened from this one has left. Unless overridden, starts afresh
    virtual void resume();

    // The keys, while this page has them. Unless overridden, Esc leaves and the others are ignored.
    // notifyCharacter returns whether the character goes into the prompt
    virtual bool notifyCharacter(char c);

    virtual void notifyEsc();

    virtual void notifyTab();

    virtual void notifyDel();

    virtual void notifyEnter();

    // Takes typing, shown in the prompt under the canvas. A page that does not has no prompt: the canvas reaches down
    // over its room
    virtual bool takesTyping() const { return false; }

    /*
     * What Opt shows on this page (the user, 2026-12-25): its keys, and what it is for; a mark at the top right says
     * there is some. An input, or a question, shows the help of the page that opened it. Null where there is none: Opt
     * then goes to the start, as it does from the help itself, so that Opt twice always does
     */
    const char *helpText() const;

    // The help of this page, as the menu tree gives it (menus.cpp); none unless given
    const char *helpNote = nullptr;

protected:
    // This page's own help: unless overridden, helpNote
    virtual const char *help() const { return helpNote; }

    // Whether help is the page's that opened it, as an input's is
    virtual bool helpFromParent() const { return false; }

public:

protected:
    Page *parent = nullptr;

    // Shows the page from the start
    virtual void enter() = 0;

    /*
     * No longer open: it has left, or another page has opened in its place, as a message shown to its parent does.
     * Gives back what the page holds only while open, such as a buffer from the heap; a page opened from this one
     * keeps it open. Unless overridden, nothing
     */
    virtual void released() { }

    // Whether page stays open while shown has the keys: it is shown, or a page shown was opened from
    static bool openUnder(const Page *page, const Page *shown);

    /*
     * On every pass of the main loop while the page is open, shown or under the page shown: for a page that keeps
     * something running while it is open, as the web view its server. Unless overridden, nothing
     */
    virtual void service() { }

public:
    // Services shown and every page it was opened from (service)
    static void serviceOpen(Page *shown);

protected:

    // Back to the page this one was opened from, which resumes
    void leave();
};


/*
 * Shows something until Esc: only the keys a view lists act, and the others do nothing (info/ui-consistency.md, R6),
 * so that a key pressed by mistake does not throw the view away
 */
class View : public Page {
public:
    explicit View(const char *n) : Page(n) { }

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

protected:
    // Esc: leaves, and whatever the view must undo first, such as the full screen's layout
    virtual void leaveView();
};


// Does its work when opened, and shows the outcome, on the screen or as a message
class CalculationBase : public View {
public:
    explicit CalculationBase(const char *n) : View(n) { }
};


// The lines of the canvas: with the prompt under it, and without, as on a page that takes no typing
constexpr uint8_t PROMPTED_LINES = 6;
constexpr uint8_t SCREEN_LINES = 7;

/*
 * The keys of numbered choices, in menus and on pages alike (the user, 2026-12-25): a block in the keyboard's left
 * corner, found by feel from its edge rather than counted along the row in the dark. 1 2 3, then Q W E under them, then
 * A S D. 0 is never among them: it is for the 1/0 questions alone (info/ui-consistency.md, R1)
 */
constexpr uint8_t CHOICE_KEYS = 9;

// The choice a key makes, from 0, letters in either case; -1 for a key that is none
int32_t choice_index(char c);

// The key of choice n, as a label shows it: a digit, or a letter in upper case
char choice_key(uint32_t n);

// A menu takes no typing, a choice key opens an entry: its lines, the most entries it can show
constexpr uint8_t MENU_MAX_ENTRIES = SCREEN_LINES;

// The entries, each on its line under its choice key; the key opens that entry
class MenuBase : public Page {
public:
    explicit MenuBase(const char *n, const uint8_t capacity = MENU_MAX_ENTRIES) : Page(n), capacity(capacity) { }

    // Adds an entry, and returns it, for building the menu tree. An entry that does not fit stops the device: the
    // menus are built at startup, so this shows on the first boot, with a backtrace on Serial
    Page *add(Page *entry);

    MenuBase *add(MenuBase *entry);

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

    // A line above the entries, such as the question a menu answers; it takes the room of one entry
    const char *heading = nullptr;

    Page *entries[CHOICE_KEYS] = {};
    uint8_t entryCount = 0;

private:
    // The most entries: the lines of the screen, or a start page that lays them out its own way, up to CHOICE_KEYS
    const uint8_t capacity;
};


/*
 * One value on one page (info/menus.md, the value page): what it is and where it came from, and under it the keys that
 * act on it, each row of keys on a line of its own, as the keyboard has them: 1 2 3, Q W E, A S D. Clear is always W.
 * An action leaves back here, and the page shows the value as it is now
 */
class ValuePage : public View {
public:
    explicit ValuePage(const char *n) : View(n) { }

    // An action on the value, under a choice key, with a short label as "Type"; returns it, for building the tree
    Page *add(char key, const char *label, Page *action);

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

    // The value's lines, as many as leave room for its rows of keys: returns how many
    virtual uint8_t describe() = 0;

private:
    typedef struct value_action_t {
        char key;
        const char *label;
        Page *page;
    } value_action_t;

    value_action_t actions[CHOICE_KEYS] = {};
    uint8_t actionCount = 0;
};


// The longest message: six lines of 20 characters, and some to spare
constexpr size_t MESSAGE_LENGTH = 192;

// A message, until a key is pressed: any key acknowledges it. The text is copied, so it may come from a temporary
class Message : public View {
public:
    Message() : View("Message") { }

    bool notifyCharacter(char c) override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

    void show(Page *returnTo, const char *message);

    // The message, then the position on two lines of its own
    void show(Page *returnTo, const char *message, const position_coords &position);

protected:
    void enter() override;

private:
    char text[MESSAGE_LENGTH] = {};
};


/*
 * The pixels are not square: 0.1038 mm across and 0.1101 mm down, the display lying down (the panel's datasheet,
 * 24.912 x 14.864 mm for 240 x 135 pixels). A length across takes PIXEL_ASPECT times the pixels of the same length
 * down; drawn pixel for pixel, a circle comes out 6% narrower than it is high
 */
constexpr double PIXEL_ASPECT = 0.1101 / 0.1038;


/*
 * The display. Text goes through print, println and printf, which write on the canvas and keep a copy of it: update()
 * sends that copy to the log, a line "SCREEN | ..." for each line shown, so that the log tells what the screen showed.
 * The canvas itself is for drawing.
 */
class Screen {
public:
    M5Canvas *canvas = nullptr;
    Message message;

    // The help Opt shows, until a key is pressed
    Message helpPage;

    // Allocates the canvas, once: the size of the whole display
    void init(M5Canvas *c);

    void print(const char *text);
    void print(char c);
    void print(uint32_t number);
    void println(const char *text = "");
    void printf(const char *format, ...) __attribute__((format(printf, 2, 3)));

    void printPosition(const position_coords &position);

    void printTime(int hours, int minutes);

    // Text in the bottom left and bottom right corners of the canvas, such as 1: Yes and 0: No under the keys they
    // name; the log has them as one line
    void printBottomCorners(const char *left, const char *right);

    /*
     * The usual layout, cleared, and shown by update(): the canvas inside a margin, above the prompt for a page that
     * takes typing, down to the bottom for one that does not. The page that has the keys decides, as it clears: a
     * page passed through on the way to another, as a wizard on the way to its next input, changes nothing
     */
    void clearScreen();

    // Of the canvas in the usual layout, as the last clearScreen laid it out: pixels
    int32_t canvasHeight() const;

    void update();

    // The whole display as canvas, the prompt area included, for graphics; restoreLayout goes back to the usual
    // canvas, frame and prompt area
    void clearFullScreen();

    void updateFullScreen();

    // The whole display as drawn so far, in the palette, without the log: for a chart shown as it is computed, its
    // finished screen then shown by updateFullScreen
    void showFullScreen();

    void restoreLayout();

    // The canvas's own font, colours and size again, after drawing in another font
    void restoreFont();

    // What is being typed, at the bottom of the display
    void drawPrompt(const char *typed);

    /*
     * Night mode, for eyes adapted to the dark: everything shown in red, by its brightness, and the backlight dimmed.
     * Done as the canvas goes to the display, so that every screen, image and antialiased glyph follows without
     * colours of its own; the screens keep drawing in their day colours. Lays the display out again
     */
    void setNight(bool on);
    bool isNight() const { return night; }

    /*
     * The backlight, out of 255, by day and at night, each kept for its mode; 0 for the default: by day as M5Unified
     * starts it, at night dim. Shown at once in the mode the screen is in
     */
    void setBrightness(uint8_t day, uint8_t nightLevel);
    uint8_t brightness() const { return night ? nightBrightness : dayBrightness; }

    // The backlight of the mode the screen is in a step brighter, 1, or dimmer, -1, on a scale of ratios, as the eye sees
    // brightness, from 6, the dimmest that shows; it stops at the ends. The new level
    uint8_t stepBrightness(int32_t step);

    /*
     * The one colour night mode does not turn plain red: a hint of orange, for the Sun's glow on the Twilight Sky,
     * which in red alone is hard to tell from the chart. Drawn at night only, as a pure blue of the brightness's 32
     * steps, which nothing else draws; at push, red as bright as the brightness, with a quarter as much green
     */
    static uint16_t nightOrange(uint8_t brightness);

private:
    void drawFrame();

    bool night = false;
    uint8_t startBrightness = 0;
    uint8_t dayBrightness = 0;
    uint8_t nightBrightness = 0;

    // Rows of the canvas from the top left, shown at x, y on the display: in red by their brightness, at night
    void push(int32_t x, int32_t y, int32_t width, int32_t height);

    // The layout the display shows: with the prompt or without; none after the whole display was used, or at the start
    bool prompted = true;
    bool laidOut = false;

    // The text written since the screen was last shown, for the log
    char shown[MESSAGE_LENGTH * 2] = {};
    size_t shownLength = 0;

    void keep(const char *text);
    void logShown();
};


// The longest text that can be typed
constexpr uint8_t INPUT_MAX_LENGTH = 20;

class KeyboardInput {
public:
    // The keys pressed since the last update; in a debug build (NAVIPUTER_SERIAL_KEYS), a character from Serial too
    void update();

    void setListener(Page *page);

    // The page that has the keys
    Page *current() const { return listener; }

    // Where Opt goes, from anywhere
    void setRoot(Page *page);

    // What has been typed
    const char *text() const { return buffer; }

    // Adds a character to what has been typed, if there is room: for a page that takes a key as another character,
    // such as a hemisphere letter in upper case
    void append(char c);

    // Replaces what has been typed, such as by an autocompletion; cut to fit
    void setText(const char *typed);

    void clearPrompt();

    void prompt();

    void lockCaps();

    void unlockCaps();

    // The page that has the keys takes typing: the layout has the prompt
    bool prompting() const;

    // A debug build: what runs when Serial brings the command character, 0x10, in place of a key (serial_files.h)
    void setSerialCommand(void (*command)()) { serialCommand = command; }

private:
    // One press of the keys: the special keys, and the characters typed
    typedef struct key_press_t {
        bool opt;
        bool tab;
        bool del;
        bool enter;
        const char *characters;
        size_t count;
    } key_press_t;

    void press(const key_press_t &keys);

    void updateFromSerial();

    char buffer[INPUT_MAX_LENGTH + 1] = {};
    uint8_t length = 0;
    Page *root = nullptr;
    Page *listener = nullptr;
    bool capsLocked = false;
    int lastSerial = 0;
    void (*serialCommand)() = nullptr;
};


/*
 * Text as the navigator types it, in text_convert.cpp. Each parser takes the whole text: nothing may follow what it
 * reads.
 */

/*
 * A spherical coordinate, latitude or longitude, in degrees, negative to the south and west:
 *   -dd.ddd                       decimal degrees, signed, no hemisphere letter
 *   dd'mm'H  dd'mm.m'H            degrees and minutes, H the hemisphere: N, S, E or W
 *   dd'mm'ss'H  dd'mm'ss.s'H      degrees, minutes and seconds
 */
bool parse_coordinate(const char *text, double *degrees);

/*
 * A sextant altitude, in degrees:
 *   dd.ddddddd   decimal degrees (fraction optional)
 *   dd'mm.m'     degrees and decimal minutes (fraction and trailing ' optional), minutes below 60
 */
bool parse_altitude(const char *text, double *degrees);

// A number as far as it reads as one; 0 if it does not
double parse_number(const char *text);


// A position as two lines, dd'mm.m N and ddd'mm.m E, without a newline at the end
void format_position(char *text, size_t size, const position_coords &position);

// A position on one line, as 60°46.7'N 22°23.2'W
void format_position_line(char *text, size_t size, const position_coords &position);

// The arrow keys, unshifted, and the page keys: up or back -1, down or on 1, else 0
int32_t arrow_step(char c);
int32_t page_step(char c);

/*
 * The keys that move a window over a list (info/ui-consistency.md, R7): the arrows a line, - and = a page, as PgUp
 * and PgDn, stopping at the ends. first is the index at the window's top. Returns whether the key was one of them
 */
bool scroll_list(char c, uint32_t *first, uint32_t window, uint32_t count);

/*
 * The same for a view of pages, where a page is the only step: the arrows and - and = alike, stopping at the ends.
 * Returns whether the key was one of them
 */
bool turn_page(char c, uint32_t *page, uint32_t pages);


/*
 * An input: asks for one value, then leaves, set telling whether it was given. Esc leaves without. An input made
 * skippable leaves without on X too, skipped telling so, for a wizard that steps over the item asked about
 */
class InputBase : public Page {
public:
    InputBase() : Page("") { }

    void notifyEsc() override;

protected:
    // An input's help is the page's that asks it
    bool helpFromParent() const override { return true; }

public:

    bool set = false;
    bool skipped = false;

    // Set before opening: X, in either case, skips
    bool skippable = false;

protected:
    void enter() override;

    // Called first by notifyCharacter: true if the key skipped, and the input has left
    bool skipKey(char c);

    // The question, on the cleared canvas
    virtual void printQuestion() = 0;

    // Clears the canvas and asks again
    void draw();

    // The value is given
    void accept();

    // The value is not given
    void cancel();
};


/*
 * A latitude or a longitude (info/ui-consistency.md, R3), typed as the time is: degrees, minutes and tenths, and the
 * hemisphere, dd'mm.m'H, against a reference shown above, the origin. Each digit typed, or / (the right arrow, shown
 * as a triangle) for the reference's in that place, its hemisphere letter too; ' closes the degrees early, . the
 * minutes. Enter takes the rest from the reference, all of it on an empty prompt; without a reference, an empty Enter
 * does nothing. A . typed in the degrees, or a - first, makes it decimal degrees instead, as many sources give them:
 * -33.86 or 33.86S south, 151.2 east. Minutes past 60 carry, a longitude past 180 goes around: the value is shown, for
 * Enter on the empty prompt to take. A latitude past 90 clears the prompt, and the question says so
 */
class CoordinateInput : public InputBase {
public:
    bool takesTyping() const override { return true; }

    // positive and negative: the hemisphere letters, N and S or E and W; the latitude's 2 digits of degrees, the
    // longitude's 3
    CoordinateInput(const char *question, char positive, char negative)
        : question(question), positive(positive), negative(negative), wide(positive == 'E') { }

    bool notifyCharacter(char c) override;

    void notifyDel() override;

    void notifyEnter() override;

    // Set before opening: the reference, the origin's latitude or longitude, if there is one
    bool hasReference = false;
    double reference = 0;

    double degrees = 0;

protected:
    void enter() override;

    void printQuestion() override;

private:
    const char *const question;
    const char positive;
    const char negative;
    const bool wide;

    bool decimal = false;       // Typed as decimal degrees
    bool proposed = false;      // A normalised value shown, for Enter to take
    double proposal = 0;
    char proposalTyped[INPUT_MAX_LENGTH + 1] = {};   // What was typed, shown above the value it makes
    const char *problem = nullptr;

    const char *pattern() const;
    void formatReference(char *text, size_t size) const;
    void afterTyped();
    void finish(const char *text);
    void take(double value);
};


// A name, as the files keep it: up to FILE_STRING_LENGTH characters, as typed. Nothing typed leaves without
class NameInput : public InputBase {
public:
    bool takesTyping() const override { return true; }

    explicit NameInput(const char *question) : question(question) { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

    file_string name = {};

protected:
    void printQuestion() override;

private:
    const char *const question;
};


/*
 * Digits in fields with separators between, such as a time hh:mm:ss or a date yyyy-mm-dd, typed against a reference
 * shown above: each digit typed, or / (the right arrow, shown as a triangle) for the reference's digit in that place,
 * so that a value close to the reference takes few keys. The separators are put in after a field's last digit; - or :
 * before it takes the digits typed as the whole field, 7 as 07. Del takes back a separator with the digit before it.
 * Enter takes the rest from the reference, all of it on an empty prompt. The last digit gives the value. A value that
 * carries, as 12:75 or 2028-02-36, is normalised (info/ui-consistency.md, R3): shown, for Enter on the empty prompt to
 * take; one out of its range clears the prompt, and the question says so
 */
class FieldsInput : public InputBase {
public:
    bool takesTyping() const override { return true; }

    // pattern: d for a digit, any other character a separator, such as "dd:dd:dd"; three fields at most
    FieldsInput(const char *question, const char *pattern) : question(question), pattern(pattern) { }

    bool notifyCharacter(char c) override;

    void notifyDel() override;

    void notifyEnter() override;

    // Set before opening: the value shown, and copied from by /
    timepoint_t reference;

    // Set before opening: what the reference is called on the screen: Now, the device's clock, unless another
    const char *referenceLabel = "Now";

    // Set before opening: lines shown above the question, such as the body the time is for; empty for none
    const char *context = "";

    // The fields given, in order
    uint32_t fields[3] = {};

protected:
    void enter() override;

    void printQuestion() override;

    // The reference written in the pattern
    virtual void formatReference(char *text, size_t size) const = 0;

    // The lines that show the reference, under the question
    virtual void printReference() const = 0;

    // Whether the fields make a value, and what the question says when they do not
    virtual bool valid() const = 0;
    virtual const char *invalidText() const = 0;

    // Carries the fields into their ranges, as 12:75 to 13:15; true if that changed them
    virtual bool normalise() { return false; }

    // The normalised value shown, for Enter to take, after what was typed
    virtual void printProposal(const char *typed) const = 0;

private:
    const char *const question;
    const char *const pattern;

    // Set when the last entry was not valid, and the question says so
    bool invalid = false;

    // Set when the last entry was normalised, and is shown for Enter to take
    bool proposed = false;
    char proposalTyped[24] = {};

    void digitTyped();
    void finish();
};

// A time of day, hh:mm:ss, against a reference time shown with its date. Past 23:59:59 it carries into days after
class TimeInput : public FieldsInput {
public:
    explicit TimeInput(const char *question) : FieldsInput(question, "dd:dd:dd") { }

    uint32_t hour() const { return fields[0]; }
    uint32_t minute() const { return fields[1]; }
    uint32_t second() const { return fields[2]; }

    // The days carried, 25:10 being 01:10 a day after
    uint32_t days() const { return daysCarried; }

protected:
    void enter() override;
    void formatReference(char *text, size_t size) const override;
    void printReference() const override;
    bool valid() const override;
    const char *invalidText() const override { return "Not a time of day"; }
    bool normalise() override;
    void printProposal(const char *typed) const override;

private:
    uint32_t daysCarried = 0;
};

// A date, yyyy-mm-dd, against a reference date
class DateInput : public FieldsInput {
public:
    explicit DateInput(const char *question) : FieldsInput(question, "dddd-dd-dd") { }

    uint32_t year() const { return fields[0]; }
    uint32_t month() const { return fields[1]; }
    uint32_t day() const { return fields[2]; }

protected:
    void formatReference(char *text, size_t size) const override;
    void printReference() const override;
    bool valid() const override;
    const char *invalidText() const override { return "Not a date 1900-2199"; }
    bool normalise() override;
    void printProposal(const char *typed) const override;
};


/*
 * One of a few choices, each on its line with its number: the number chooses, and nothing else does, Enter included
 * (info/ui-consistency.md, R4); the common choice goes under 1. The question and the choices are set before opening
 */
class ChoiceInput : public InputBase {
public:
    bool notifyCharacter(char c) override;

    // Set before opening: lines shown above the question, such as the body; empty for none
    const char *context = "";

    const char *question = "";
    const char *const *choices = nullptr;
    uint32_t count = 0;

    // The choice made, from 0
    uint32_t chosen = 0;

protected:
    void printQuestion() override;
};


/*
 * A question with two answers, each named in the corner over its key (info/ui-consistency.md, R1): 0 goes ahead, 1
 * keeps, as Esc does. Nothing else answers it, Enter included, so that a key meant for the page before cannot
 */
class YesNoInput : public InputBase {
public:
    bool notifyCharacter(char c) override;

    // Set before opening: the question, and what each answer does, as Keep and Delete
    const char *question = "";
    const char *keepLabel = "No";
    const char *goLabel = "Yes";

    // 0 was pressed
    bool goAhead = false;

protected:
    void printQuestion() override;
};


/*
 * A destructive action, as every one is guarded (info/ui-consistency.md, R1 and R2): opened by a digit, never by 0,
 * it asks a question that says what would be lost, and 0 goes ahead. Where nothing would be lost, a message says so
 * and nothing is asked
 */
class GuardedAction : public Page {
public:
    explicit GuardedAction(const char *n) : Page(n) { }

    void resume() override;

protected:
    void enter() override;

    // The question, saying what would be lost; false where nothing would, the text then the message to show
    virtual bool ask(char *text, size_t size) = 0;

    // The word on the 0 corner, such as Clear or Delete
    virtual const char *verb() const { return "Clear"; }

    // After 0: does it, and shows the outcome
    virtual void act() = 0;

private:
    YesNoInput question;
    char text[MESSAGE_LENGTH] = {};
};


/*
 * Wizards: pages driven by a state. A wizard opens its inputs one by one, and when each one leaves, resume() takes
 * the state on from there. enter() starts from the first state.
 */

class WizardBase : public Page {
public:
    explicit WizardBase(const char *n) : Page(n) { }
};


// A latitude, then a longitude; done() acts on them
class PointWizard : public WizardBase {
public:
    explicit PointWizard(const char *n) : WizardBase(n) { }

    void resume() override;

protected:
    void enter() override;

    virtual void done() = 0;

    // The position typed against, the origin, if there is one
    virtual bool reference(position_coords *position) const;

    CoordinateInput latitudeInput{"Latitude", 'N', 'S'};
    CoordinateInput longitudeInput{"Longitude", 'E', 'W'};

private:
    enum {
        LATITUDE,
        LONGITUDE
    } state = LATITUDE;
};


/*
 * A number, typed on the wizard's own page, as every typed input takes it (info/ui-consistency.md, R3): the question
 * says the unit, and the value now is shown where there is one. Enter on an empty prompt takes the value shown, and
 * does nothing where none is. A value on a circle is normalised, 405 degrees being 45; where that changed what was
 * typed, the normalised value is shown instead of taken, and an empty Enter takes it. A value with ends is checked
 * against them: one outside, or not a number, clears the prompt, and the question says why. done() stores input, and
 * says what it stored or leaves
 */
class ScalarWizard : public WizardBase {
public:
    bool takesTyping() const override { return true; }

    explicit ScalarWizard(const char *n) : WizardBase(n) { }

    bool notifyCharacter(char c) override;

    void notifyEnter() override;

protected:
    void enter() override;

    // The question and its unit, on the cleared canvas
    virtual void printQuestion() = 0;

    // The value now, shown and taken by Enter on an empty prompt; false where there is none
    virtual bool current(double *value) const;

    // What the value shown is called: Now, or Default where it is not a setting's
    virtual const char *currentLabel() const { return "Now"; }

    // The circle the value goes around, such as 360 for a course; 0 for a value with ends
    virtual double circle() const { return 0; }

    // The ends of a value that has them
    virtual double lowest() const { return 0; }
    virtual double highest() const { return INFINITY; }

    // The value as shown, with its unit
    virtual void formatValue(char *text, size_t size, double value) const;

    virtual void done() = 0;

    double input = 0;

private:
    // A normalised value shown, for Enter to take
    bool proposed = false;
    double proposal = 0;
    char proposalTyped[INPUT_MAX_LENGTH + 1] = {};

    // What was wrong with the last entry, shown with the question; nullptr when nothing was
    char problem[32] = {};

    void draw();
    void take(double value);
};


extern Screen screen;
extern KeyboardInput keys;

#endif //NAVIPUTER_SCREEN_H
