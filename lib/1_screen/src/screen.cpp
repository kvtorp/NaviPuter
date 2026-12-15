#include "screen.h"
#include <Arduino.h>
#include <M5Cardputer.h>
#include "navi_font.h"


/*
 * The layout of the display, 240 by 135 pixels lying down: the canvas at the top, inside a margin, and for a page that
 * takes typing the prompt at the bottom, under a subdued red line. Without it, the canvas reaches down to the margin at the
 * bottom
 */
static constexpr int32_t DISPLAY_WIDTH = 240;
static constexpr int32_t DISPLAY_HEIGHT = 135;

static constexpr int32_t PROMPT_HEIGHT = 20;
static constexpr int32_t PROMPT_TOP = DISPLAY_HEIGHT - PROMPT_HEIGHT;
// The typed text, after the > sign
static constexpr int32_t PROMPT_TEXT_LEFT = 12;

// The line above the prompt
static constexpr int32_t FRAME_TOP = PROMPT_TOP - 3;
// Its colour: a subdued red, RGB 165, 45, 45 in RGB565
static constexpr uint16_t FRAME_COLOUR = ((165 & 0xF8) << 8) | ((45 & 0xFC) << 3) | (45 >> 3);

static constexpr int32_t CANVAS_LEFT = 2;
static constexpr int32_t CANVAS_TOP = 2;
static constexpr int32_t CANVAS_WIDTH = DISPLAY_WIDTH - 2 * CANVAS_LEFT;
// Ends 4 pixels above the line; without the prompt, at the margin
static constexpr int32_t PROMPTED_CANVAS_HEIGHT = FRAME_TOP - 4 - CANVAS_TOP;
static constexpr int32_t FULL_CANVAS_HEIGHT = DISPLAY_HEIGHT - 2 * CANVAS_TOP;


Screen screen;
KeyboardInput keys;


// ************** Page

void Page::open(Page *returnTo) {
    parent = returnTo;
    keys.setListener(this);
    keys.clearPrompt();

    enter();
}

void Page::resume() {
    enter();
}

void Page::leave() {
    keys.setListener(parent);
    keys.clearPrompt();

    parent->resume();
}

bool Page::notifyCharacter(const char c) {
    return false;
}

void Page::notifyEsc() {
    leave();
}

void Page::notifyTab() {
}

void Page::notifyDel() {
}

void Page::notifyEnter() {
}


// ************** View

bool View::notifyCharacter(const char c) {
    (void) c;
    return false;
}

void View::notifyEsc() {
    leaveView();
}

void View::notifyTab() {
}

void View::notifyDel() {
}

void View::notifyEnter() {
}

void View::leaveView() {
    leave();
}


bool Message::notifyCharacter(const char c) {
    (void) c;
    leaveView();
    return false;
}

void Message::notifyTab() {
    leaveView();
}

void Message::notifyDel() {
    leaveView();
}

void Message::notifyEnter() {
    leaveView();
}


// ************** MenuBase

Page *MenuBase::add(Page *entry) {
    if (entryCount >= MENU_MAX_ENTRIES) {
        LOG_ERROR("ER0603", "Menu %s is full: %s does not fit", name, entry->name);
        Serial.flush();
        abort();
    }

    entries[entryCount] = entry;
    entryCount++;

    return entry;
}

MenuBase *MenuBase::add(MenuBase *entry) {
    add(static_cast<Page *>(entry));

    return entry;
}

void MenuBase::enter() {
    screen.clearScreen();

    for (uint32_t i = 0; i < entryCount; i++) {
        screen.print(i + 1);
        screen.print(": ");
        screen.println(entries[i]->name);
    }

    screen.update();
}

bool MenuBase::notifyCharacter(const char c) {
    const int chosen = c - '1';

    if (chosen < 0 || chosen >= entryCount) {
        // Not a menu entry
        return false;
    }

    LOG_STATUS("Menu %s > %s", name, entries[chosen]->name);
    entries[chosen]->open(this);

    return false;
}


// ************** Message

void Message::show(Page *returnTo, const char *message) {
    snprintf(text, sizeof(text), "%s", message);

    open(returnTo);
}

void Message::show(Page *returnTo, const char *message, const position_coords &position) {
    char positionText[32];
    format_position(positionText, sizeof(positionText), position);
    snprintf(text, sizeof(text), "%s\n%s", message, positionText);

    open(returnTo);
}

void Message::enter() {
    screen.clearScreen();
    screen.println(text);
    screen.update();
}


// ************** Screen

void Screen::init(M5Canvas *c) {
    M5Cardputer.Display.setRotation(1);
    M5Cardputer.Display.setTextSize(1);

    /*
     * The font is antialiased: each pixel of a glyph is blended with the background. The background is given, black,
     * so that the display need not be read back to blend with; the canvas could, but needs no more than the display.
     */
    const bool displayFont = M5Cardputer.Display.loadFont(NaviMono);
    M5Cardputer.Display.setTextColor(TFT_WHITE, TFT_BLACK);

    canvas = c;

    const bool canvasFont = canvas->loadFont(NaviMono);
    canvas->setTextColor(TFT_WHITE, TFT_BLACK);
    canvas->setTextSize(1);

    if (!displayFont || !canvasFont) {
        LOG_ERROR("ER0605", "The font of the screen could not be loaded");
    }

    // Once, for good: allocating as the screens change could fail on a fragmented heap, and leave the screen blank
    const void *allocated = canvas->createSprite(DISPLAY_WIDTH, DISPLAY_HEIGHT);

    if (allocated == nullptr) {
        LOG_ERROR("ER0604", "No memory for the canvas, %ld by %ld", (long) DISPLAY_WIDTH, (long) DISPLAY_HEIGHT);
    }

    canvas->setTextScroll(true);
    clearScreen();
}

void Screen::printPosition(const position_coords &position) {
    char text[32];
    format_position(text, sizeof(text), position);

    println(text);
}

void Screen::printTime(const int hours, const int minutes) {
    printf("%d:%02d\n", hours, minutes);
}

// Drawn, not printed, so that the cursor and the text before stay as they are
void Screen::printBottomCorners(const char *left, const char *right) {
    canvas->setTextDatum(textdatum_t::bottom_left);
    canvas->drawString(left, 0, canvasHeight() - 1);
    canvas->setTextDatum(textdatum_t::bottom_right);
    canvas->drawString(right, CANVAS_WIDTH - 1, canvasHeight() - 1);
    canvas->setTextDatum(textdatum_t::top_left);

    keep(left);
    keep(" ... ");
    keep(right);
    keep("\n");
}


// ************** Text, on the canvas and in the log

void Screen::print(const char *text) {
    canvas->print(text);
    keep(text);
}

void Screen::print(const char c) {
    const char text[2] = { c, 0 };
    print(text);
}

void Screen::print(const uint32_t number) {
    printf("%lu", (unsigned long) number);
}

void Screen::println(const char *text) {
    print(text);
    print('\n');
}

void Screen::printf(const char *format, ...) {
    char text[MESSAGE_LENGTH];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    print(text);
}

// What does not fit is left out of the log, never off the screen
void Screen::keep(const char *text) {
    const size_t length = strlen(text);
    const size_t room = sizeof(shown) - 1 - shownLength;
    const size_t kept = length < room ? length : room;

    memcpy(shown + shownLength, text, kept);
    shownLength += kept;
    shown[shownLength] = 0;
}

void Screen::logShown() {
    char *line = shown;

    while (shownLength > 0 && *line != 0) {
        char *end = strchr(line, '\n');
        const bool last = end == nullptr;

        if (!last) {
            *end = 0;
        }

        log_text("SCREEN | %s\n", line);
        line = last ? line + strlen(line) : end + 1;
    }

    shownLength = 0;
    shown[0] = 0;
}

/*
 * Laid out again when the page that has the keys wants the other layout, or after the whole display was used: the
 * display cleared, and the frame and the prompt drawn if it takes typing. Text wraps and scrolls inside the scroll
 * rectangle: the part of the canvas that update() shows
 */
void Screen::clearScreen() {
    const bool wanted = keys.prompting();

    if (!laidOut || wanted != prompted) {
        prompted = wanted;
        laidOut = true;
        M5Cardputer.Display.fillScreen(TFT_BLACK);

        if (prompted) {
            drawFrame();
            keys.prompt();
        }
    }

    shownLength = 0;
    shown[0] = 0;
    canvas->fillSprite(TFT_BLACK);
    canvas->setScrollRect(0, 0, CANVAS_WIDTH, canvasHeight());
    canvas->setCursor(0, 0);
}

int32_t Screen::canvasHeight() const {
    return prompted ? PROMPTED_CANVAS_HEIGHT : FULL_CANVAS_HEIGHT;
}

// Only the canvas of the layout: the rest of the canvas is not used in it
void Screen::update() {
    logShown();
    M5Cardputer.Display.setClipRect(CANVAS_LEFT, CANVAS_TOP, CANVAS_WIDTH, canvasHeight());
    canvas->pushSprite(CANVAS_LEFT, CANVAS_TOP);
    M5Cardputer.Display.clearClipRect();
}

void Screen::clearFullScreen() {
    laidOut = false;
    shownLength = 0;
    shown[0] = 0;
    canvas->fillSprite(TFT_BLACK);
    canvas->clearScrollRect();
    canvas->setCursor(0, 0);
}

void Screen::updateFullScreen() {
    logShown();
    canvas->pushSprite(0, 0);
}

void Screen::restoreLayout() {
    laidOut = false;
    clearScreen();
}

// Only in the layout with the prompt; the next clearScreen draws it if the page takes typing
void Screen::drawPrompt(const char *typed) {
    if (!laidOut || !prompted) {
        return;
    }

    M5Cardputer.Display.fillRect(0, PROMPT_TOP, DISPLAY_WIDTH, PROMPT_HEIGHT, TFT_BLACK);
    M5Cardputer.Display.drawString(">", 0, PROMPT_TOP);
    M5Cardputer.Display.drawString(typed, PROMPT_TEXT_LEFT, PROMPT_TOP);
}

// The line above the prompt, and the sides beside it down to the bottom edge; the prompt covers all of the sides
// but the top 3 pixels
void Screen::drawFrame() {
    M5Cardputer.Display.drawFastHLine(0, FRAME_TOP, DISPLAY_WIDTH, FRAME_COLOUR);
    M5Cardputer.Display.drawFastVLine(0, FRAME_TOP, DISPLAY_HEIGHT - FRAME_TOP, FRAME_COLOUR);
    M5Cardputer.Display.drawFastVLine(DISPLAY_WIDTH - 1, FRAME_TOP, DISPLAY_HEIGHT - FRAME_TOP, FRAME_COLOUR);
}


// ************** KeyboardInput

// Serial keys drive the device as its keyboard does, for testing it unattended. Never in a release build
// (info/release-checklist.md)
#if NAVIPUTER_SERIAL_KEYS && defined(NAVIPUTER_RELEASE)
#error "NAVIPUTER_SERIAL_KEYS is for debug builds only: remove it from build_flags for a release"
#endif

void KeyboardInput::update() {
#if NAVIPUTER_SERIAL_KEYS
    updateFromSerial();
#endif

    if (!M5Cardputer.Keyboard.isChange()) {
        return;
    }

    if (!M5Cardputer.Keyboard.isPressed()) {
        return;
    }

    Keyboard_Class::KeysState status = M5Cardputer.Keyboard.keysState();
    const key_press_t keys = { status.opt, status.tab, status.del, status.enter, status.word.data(),
                               status.word.size() };
    press(keys);
}

/*
 * One character from Serial, as a key pressed, so that a script on the PC uses the device as the navigator does and
 * the screens really change. Enter is CR or LF (CR LF counts once), Tab is TAB, Del is BS or DEL, Esc is ESC or `,
 * Opt is Ctrl-O; every other printable character is itself. One a call, so the screen keeps up
 */
void KeyboardInput::updateFromSerial() {
    if (Serial.available() <= 0) {
        return;
    }

    const int c = Serial.read();
    const bool feedAfterReturn = c == '\n' && lastSerial == '\r';
    lastSerial = c;

    if (feedAfterReturn) {
        return;
    }

    const char character = c == 0x1B ? '`' : (char) c;
    const bool printable = character >= 0x20 && character < 0x7F;
    const key_press_t keys = { c == 0x0F, c == '\t', c == 0x08 || c == 0x7F, c == '\r' || c == '\n', &character,
                               (size_t) (printable ? 1 : 0) };
    press(keys);
}

void KeyboardInput::press(const key_press_t &keys) {
    if (keys.opt || !listener) {
        root->open(root);
        return;
    }

    if (keys.tab) {
        listener->notifyTab();
    }

    if (keys.del) {
        listener->notifyDel();

        if (length > 0) {
            length--;
            buffer[length] = '\0';
            prompt();
        }
    }

    if (keys.enter) {
        listener->notifyEnter();
    }

    for (size_t i = 0; i < keys.count; i++) {
        char c = keys.characters[i];

        if (capsLocked && c >= 'a' && c <= 'z') {
            c = c - 'a' + 'A';
        }

        // The Esc key
        if (c == '`') {
            listener->notifyEsc();
            continue;
        }

        if (length >= INPUT_MAX_LENGTH) {
            continue;
        }

        const bool accepted = listener->notifyCharacter(c);

        if (accepted) {
            append(c);
        }
    }
}

void KeyboardInput::setListener(Page *page) {
    listener = page;
}

void KeyboardInput::setRoot(Page *page) {
    root = page;
}

void KeyboardInput::append(const char c) {
    if (length >= INPUT_MAX_LENGTH) {
        return;
    }

    buffer[length] = c;
    length++;
    buffer[length] = '\0';

    prompt();
}

void KeyboardInput::setText(const char *typed) {
    strncpy(buffer, typed, INPUT_MAX_LENGTH);
    buffer[INPUT_MAX_LENGTH] = '\0';
    length = strlen(buffer);

    prompt();
}

void KeyboardInput::clearPrompt() {
    length = 0;
    buffer[0] = '\0';

    prompt();
}

void KeyboardInput::prompt() {
    screen.drawPrompt(buffer);
}

bool KeyboardInput::prompting() const {
    return listener != nullptr && listener->takesTyping();
}

void KeyboardInput::lockCaps() {
    capsLocked = true;
}

void KeyboardInput::unlockCaps() {
    capsLocked = false;
}


// ************** Inputs

void InputBase::enter() {
    set = false;
    skipped = false;

    draw();
}

void InputBase::draw() {
    screen.clearScreen();
    printQuestion();
    screen.update();
}

void InputBase::notifyEsc() {
    cancel();
}

void InputBase::accept() {
    set = true;
    leave();
}

void InputBase::cancel() {
    set = false;
    leave();
}

bool InputBase::skipKey(const char c) {
    if (!skippable || (c != 'x' && c != 'X')) {
        return false;
    }

    skipped = true;
    cancel();
    return true;
}


bool CoordinateInput::notifyCharacter(const char c) {
    const char upper = (char) toupper(c);

    if (upper == positive || upper == negative) {
        // Written in upper case, the way the hemisphere is shown
        keys.append(upper);
        return false;
    }

    return (c >= '0' && c <= '9') || c == '-' || c == '\'' || c == '.';
}

void CoordinateInput::notifyEnter() {
    const bool parsed = parse_coordinate(keys.text(), &degrees);

    if (!parsed) {
        // Not an angle: as for Esc, nothing is set
        cancel();
        return;
    }

    accept();
}

void CoordinateInput::printQuestion() {
    screen.println(question);
}


bool TripleInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '-';
}

void TripleInput::notifyEnter() {
    const bool parsed = parse_triple(keys.text(), &first, &second, &third);

    if (!parsed) {
        // Not three numbers: as for Esc, nothing is set
        cancel();
        return;
    }

    accept();
}

// ************** Fields

static constexpr size_t FIELDS_TEXT_LENGTH = 16;

void FieldsInput::enter() {
    invalid = false;

    InputBase::enter();
}

void FieldsInput::printQuestion() {
    if (context[0] != '\0') {
        screen.println(context);
    }

    screen.println(question);
    printReference();
    screen.println("▶ repeats a digit");

    if (invalid) {
        screen.println(invalidText());
    }
}

// Every key is put in here, not by the keyboard: a digit, the reference's digit for /, a field closed early
bool FieldsInput::notifyCharacter(const char c) {
    if (skipKey(c)) {
        return false;
    }

    const char *typed = keys.text();
    const size_t length = strlen(typed);
    const size_t full = strlen(pattern);

    if (length >= full) {
        return false;
    }

    char referenceText[FIELDS_TEXT_LENGTH + 1] = {};
    formatReference(referenceText, sizeof(referenceText));

    // The field the next digit goes in: from after the last separator to the next one
    size_t start = length;

    while (start > 0 && pattern[start - 1] == 'd') {
        start--;
    }

    size_t end = length;

    while (pattern[end] == 'd') {
        end++;
    }

    const bool closedEarly = (c == '-' || c == ':') && length > start;
    const bool digit = c >= '0' && c <= '9';
    const bool repeated = c == '/';

    if (closedEarly) {
        // The digits typed are the whole field: zeros before them
        char padded[FIELDS_TEXT_LENGTH + 1] = {};
        const size_t zeros = end - length;
        memcpy(padded, typed, start);
        memset(padded + start, '0', zeros);
        memcpy(padded + start + zeros, typed + start, length - start);
        keys.setText(padded);
    }

    if (digit) {
        keys.append(c);
    }

    if (repeated) {
        keys.append(referenceText[length]);
    }

    if (closedEarly || digit || repeated) {
        digitTyped();
    }

    return false;
}

// After a field's last digit its separator; after the last digit, the value
void FieldsInput::digitTyped() {
    const size_t length = strlen(keys.text());

    if (pattern[length] != '\0' && pattern[length] != 'd') {
        keys.append(pattern[length]);
        return;
    }

    if (pattern[length] == 'd') {
        return;
    }

    finish();
}

// The rest from the reference
void FieldsInput::notifyEnter() {
    char referenceText[FIELDS_TEXT_LENGTH + 1] = {};
    formatReference(referenceText, sizeof(referenceText));

    char completed[FIELDS_TEXT_LENGTH + 1] = {};
    const char *typed = keys.text();
    const size_t length = strlen(typed);
    memcpy(completed, typed, length);
    strncpy(completed + length, referenceText + length, FIELDS_TEXT_LENGTH - length);
    keys.setText(completed);

    finish();
}

void FieldsInput::finish() {
    const char *typed = keys.text();
    uint32_t field = 0;

    for (int f = 0; f < 3; f++) {
        fields[f] = 0;
    }

    for (size_t n = 0; pattern[n] != '\0' && field < 3; n++) {
        if (pattern[n] != 'd') {
            field++;
            continue;
        }

        fields[field] = fields[field] * 10 + (typed[n] - '0');
    }

    if (!valid()) {
        LOG_ERROR("ER0610", "Not valid: %s", typed);
        invalid = true;
        keys.clearPrompt();
        draw();
        return;
    }

    accept();
}

// The keyboard takes back the last character after this: a separator goes here, so that its digit goes with it
void FieldsInput::notifyDel() {
    const char *typed = keys.text();
    const size_t length = strlen(typed);

    if (length == 0 || pattern[length - 1] == 'd') {
        return;
    }

    char shorter[FIELDS_TEXT_LENGTH + 1] = {};
    memcpy(shorter, typed, length - 1);
    keys.setText(shorter);
}


void TimeInput::formatReference(char *text, const size_t size) const {
    snprintf(text, size, "%02lu:%02lu:%02lu", (unsigned long) (reference.hour % 100),
             (unsigned long) (reference.minute % 100), (unsigned long) (reference.second % 100));
}

void TimeInput::printReference() const {
    screen.printf("%s: %02lu:%02lu:%02lu\n", referenceLabel, (unsigned long) reference.hour,
                  (unsigned long) reference.minute, (unsigned long) reference.second);
    screen.printf("Date: %04lu-%02lu-%02lu\n", (unsigned long) reference.year, (unsigned long) reference.month,
                  (unsigned long) reference.day);
}

bool TimeInput::valid() const {
    return hour() <= 23 && minute() <= 59 && second() <= 59;
}


void DateInput::formatReference(char *text, const size_t size) const {
    snprintf(text, size, "%04lu-%02lu-%02lu", (unsigned long) (reference.year % 10000),
             (unsigned long) (reference.month % 100), (unsigned long) (reference.day % 100));
}

void DateInput::printReference() const {
    screen.printf("%s: %04lu-%02lu-%02lu\n", referenceLabel, (unsigned long) reference.year,
                  (unsigned long) reference.month, (unsigned long) reference.day);
}

// The days of the month, February with the Gregorian leap years
static uint32_t days_in_month(const uint32_t year, const uint32_t month) {
    static const uint8_t DAYS[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;

    return month == 2 && leap ? 29 : DAYS[month - 1];
}

bool DateInput::valid() const {
    return year() >= 1900 && year() <= 2199 && month() >= 1 && month() <= 12 && day() >= 1 &&
           day() <= days_in_month(year(), month());
}


// ************** Choice

void YesNoInput::printQuestion() {
    char keep[24];
    char go[24];
    snprintf(keep, sizeof(keep), "1: %s", keepLabel);
    snprintf(go, sizeof(go), "0: %s", goLabel);

    screen.println(question);
    screen.printBottomCorners(keep, go);
}

bool YesNoInput::notifyCharacter(const char c) {
    if (c != '1' && c != '0') {
        return false;
    }

    goAhead = c == '0';
    accept();
    return false;
}


void GuardedAction::enter() {
    const bool something = ask(text, sizeof(text));

    if (!something) {
        screen.message.show(parent, text);
        return;
    }

    question.question = text;
    question.keepLabel = "Keep";
    question.goLabel = verb();
    question.open(this);
}

void GuardedAction::resume() {
    if (!question.set || !question.goAhead) {
        leave();
        return;
    }

    act();
}


void ChoiceInput::printQuestion() {
    if (context[0] != '\0') {
        screen.println(context);
    }

    screen.println(question);

    for (uint32_t n = 0; n < count; n++) {
        screen.printf("%lu: %s\n", (unsigned long) (n + 1), choices[n]);
    }
}

bool ChoiceInput::notifyCharacter(const char c) {
    if (skipKey(c)) {
        return false;
    }

    if (c < '1' || c >= '1' + (char) count) {
        return false;
    }

    chosen = c - '1';
    accept();
    return false;
}



bool NameInput::notifyCharacter(const char c) {
    return c >= ' ' && c <= '~' && strlen(keys.text()) < FILE_STRING_LENGTH;
}

void NameInput::notifyEnter() {
    name = {};
    strncpy(name.buffer, keys.text(), FILE_STRING_LENGTH);

    if (name.buffer[0] == 0) {
        cancel();
        return;
    }

    accept();
}

void NameInput::printQuestion() {
    screen.println(question);
    screen.printf("Up to %u characters", (unsigned) FILE_STRING_LENGTH);
}

void TripleInput::printQuestion() {
    screen.println(question);
    screen.println(format);
}


// ************** Wizards

void PointWizard::enter() {
    state = LATITUDE;
    latitudeInput.open(this);
}

void PointWizard::resume() {
    switch (state) {
        case LATITUDE:
            // Esc, or not an angle: nothing is set, back where the wizard was opened
            if (!latitudeInput.set) {
                leave();
                return;
            }

            state = LONGITUDE;
            longitudeInput.open(this);
            return;

        case LONGITUDE:
            if (!longitudeInput.set) {
                leave();
                return;
            }

            done();
            return;
    }
}


int32_t arrow_step(const char c) {
    return c == ';' || c == ',' ? -1 : c == '.' || c == '/' ? 1 : 0;
}

int32_t page_step(const char c) {
    return c == '-' ? -1 : c == '=' ? 1 : 0;
}

bool scroll_list(const char c, uint32_t *first, const uint32_t window, const uint32_t count) {
    const int32_t line = arrow_step(c);
    const int32_t page = page_step(c);
    const uint32_t last = count > window ? count - window : 0;

    if (line == 0 && page == 0) {
        return false;
    }

    const int64_t moved = (int64_t) *first + line + page * (int64_t) window;
    *first = moved < 0 ? 0 : moved > last ? last : (uint32_t) moved;
    return true;
}

bool turn_page(const char c, uint32_t *page, const uint32_t pages) {
    const int32_t step = arrow_step(c) + page_step(c);

    if (arrow_step(c) == 0 && page_step(c) == 0) {
        return false;
    }

    const int64_t moved = (int64_t) *page + step;
    *page = moved < 0 ? 0 : moved >= pages ? (pages > 0 ? pages - 1 : 0) : (uint32_t) moved;
    return true;
}


void ScalarWizard::enter() {
    proposed = false;
    problem[0] = 0;
    draw();
}

void ScalarWizard::draw() {
    char text[24];
    double now = 0;

    screen.clearScreen();
    printQuestion();

    if (current(&now)) {
        formatValue(text, sizeof(text), now);
        screen.printf("Now %s\n", text);
    }

    if (problem[0] != 0) {
        screen.println(problem);
    }

    if (proposed) {
        formatValue(text, sizeof(text), proposal);
        screen.printf("%s is %s\n", proposalTyped, text);
        screen.println("Enter: take it");
    }

    screen.update();
}

bool ScalarWizard::current(double *value) const {
    (void) value;
    return false;
}

void ScalarWizard::formatValue(char *text, const size_t size, const double value) const {
    snprintf(text, size, "%.1f", value);
}

// A value on a circle may be typed negative, as 45 degrees to port of north
bool ScalarWizard::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '.' || (c == '-' && circle() > 0 && keys.text()[0] == 0);
}

void ScalarWizard::notifyEnter() {
    char typed[INPUT_MAX_LENGTH + 1] = {};
    strncpy(typed, keys.text(), INPUT_MAX_LENGTH);
    keys.clearPrompt();

    double value = 0;

    // An empty prompt: the value shown, the normalised one before the one now; none shown, nothing
    if (typed[0] == 0) {
        if (proposed) {
            take(proposal);
            return;
        }

        const bool shown = current(&value);

        if (shown) {
            take(value);
        }

        return;
    }

    char *end = nullptr;
    value = strtod(typed, &end);
    proposed = false;

    if (end == typed || *end != 0) {
        strncpy(problem, "Not a number", sizeof(problem) - 1);
        draw();
        return;
    }

    const double turn = circle();
    const double normalised = turn > 0 ? fmod(fmod(value, turn) + turn, turn) : value;

    if (turn == 0 && (normalised < lowest() || normalised > highest())) {
        char low[24];
        char high[24];
        formatValue(low, sizeof(low), lowest());
        formatValue(high, sizeof(high), highest());
        snprintf(problem, sizeof(problem), isinf(highest()) ? "Not below %s" : "From %s to %s", low, high);
        draw();
        return;
    }

    // Normalising changed it: shown, for Enter to take
    if (fabs(normalised - value) > 1e-9) {
        problem[0] = 0;
        proposed = true;
        proposal = normalised;
        strncpy(proposalTyped, typed, INPUT_MAX_LENGTH);
        draw();
        return;
    }

    take(value);
}

void ScalarWizard::take(const double value) {
    proposed = false;
    problem[0] = 0;
    input = value;
    done();
}
