#include "screen.h"
#include <Arduino.h>
#include <M5Cardputer.h>
#include "navi_font.h"
#include <calendar.h>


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

// Night mode: the backlight out of 255 unless the navigator set it; by day it is as M5Unified starts it
static constexpr uint8_t NIGHT_BRIGHTNESS = 24;

/*
 * The backlight's steps, by ratios, as the eye sees brightness: from 6, below which the display shows nothing, a third
 * or so more each step at the low end, a fifth or less at the high end, where larger jumps stand out
 */
static constexpr uint8_t BRIGHTNESS_STEPS[] = { 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 224, 255 };
static constexpr int32_t BRIGHTNESS_STEP_COUNT = sizeof(BRIGHTNESS_STEPS);
// The text drawn on the display itself, the prompt: white by day, full red at night
static constexpr uint16_t NIGHT_TEXT_COLOUR = 0xF800;

static constexpr int32_t CANVAS_LEFT = 2;
static constexpr int32_t CANVAS_TOP = 2;
static constexpr int32_t CANVAS_WIDTH = DISPLAY_WIDTH - 2 * CANVAS_LEFT;
// Ends 4 pixels above the line; without the prompt, at the margin
static constexpr int32_t PROMPTED_CANVAS_HEIGHT = FRAME_TOP - 4 - CANVAS_TOP;
static constexpr int32_t FULL_CANVAS_HEIGHT = DISPLAY_HEIGHT - 2 * CANVAS_TOP;


Screen screen;
KeyboardInput keys;


// ************** Page

bool page_memory_held(const bool held, const char *page, const size_t bytes) {
    if (!held) {
        LOG_ERROR("ER0611", "No memory for the page %s, %u bytes", page, (unsigned) bytes);
    }

    return held;
}

// The most pages open at once, one opened from the next: a guard against a loop of parents, which the root makes
static constexpr int MOST_OPEN = 32;

void Page::open(Page *returnTo) {
    // The pages open until now that this one does not keep open are released, before their parents change
    Page *was = keys.current();

    for (int n = 0; was != nullptr && n < MOST_OPEN; n++) {
        Page *const above = was->parent == was ? nullptr : was->parent;

        if (was != this && !openUnder(was, returnTo)) {
            was->released();
        }

        was = above;
    }

    parent = returnTo;
    keys.setListener(this);
    keys.clearPrompt();

    enter();
}

const char *Page::helpText() const {
    const Page *page = this;

    for (int n = 0; page != nullptr && n < MOST_OPEN; n++) {
        const char *text = page->help();

        if (text != nullptr || !page->helpFromParent() || page->parent == page) {
            return text;
        }

        page = page->parent;
    }

    return nullptr;
}

bool Page::openUnder(const Page *page, const Page *shown) {
    for (int n = 0; shown != nullptr && n < MOST_OPEN; n++) {
        if (shown == page) {
            return true;
        }

        shown = shown->parent == shown ? nullptr : shown->parent;
    }

    return false;
}

void Page::serviceOpen(Page *shown) {
    for (int n = 0; shown != nullptr && n < MOST_OPEN; n++) {
        shown->service();
        shown = shown->parent == shown ? nullptr : shown->parent;
    }
}

void Page::resume() {
    enter();
}

void Page::leave() {
    released();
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


// ************** Choice keys

static constexpr char CHOICE_KEY_LABELS[CHOICE_KEYS + 1] = "123QWEASD";

int32_t choice_index(const char c) {
    const char upper = c >= 'a' && c <= 'z' ? (char) (c - 'a' + 'A') : c;

    for (int32_t n = 0; n < CHOICE_KEYS; n++) {
        if (CHOICE_KEY_LABELS[n] == upper) {
            return n;
        }
    }

    return -1;
}

char choice_key(const uint32_t n) {
    return n < CHOICE_KEYS ? CHOICE_KEY_LABELS[n] : '?';
}


// ************** MenuBase

Page *MenuBase::add(Page *entry) {
    if (entryCount >= capacity || entryCount >= CHOICE_KEYS) {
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

    if (heading != nullptr) {
        screen.println(heading);
    }

    for (uint32_t i = 0; i < entryCount; i++) {
        screen.print(choice_key(i));
        screen.print(": ");
        screen.println(entries[i]->name);
    }

    screen.update();
}

bool MenuBase::notifyCharacter(const char c) {
    const int32_t chosen = choice_index(c);

    if (chosen < 0 || chosen >= entryCount) {
        // Not a menu entry
        return false;
    }

    LOG_STATUS("Menu %s > %s", name, entries[chosen]->name);
    entries[chosen]->open(this);

    return false;
}


// ************** ValuePage

Page *ValuePage::add(const char key, const char *label, Page *action) {
    const int32_t at = choice_index(key);

    if (at < 0 || actionCount >= CHOICE_KEYS) {
        LOG_ERROR("ER0613", "Value page %s: %s cannot go on key %c", name, label, key);
        Serial.flush();
        abort();
    }

    actions[actionCount] = { choice_key((uint32_t) at), label, action };
    actionCount++;

    return action;
}

// The row of keys a choice key is on: 1 2 3, Q W E, A S D
static int32_t key_row(const char key) {
    return choice_index(key) / 3;
}

void ValuePage::enter() {
    screen.clearScreen();
    uint8_t lines = describe();

    // The rows of keys that have actions, at the foot of the screen, so that each row is where its keys are
    uint8_t rows = 0;

    for (int32_t row = 0; row < CHOICE_KEYS / 3; row++) {
        bool used = false;

        for (uint8_t n = 0; n < actionCount; n++) {
            used = used || key_row(actions[n].key) == row;
        }

        rows += used ? 1 : 0;
    }

    for (; lines + rows < SCREEN_LINES; lines++) {
        screen.println();
    }

    for (int32_t row = 0; row < CHOICE_KEYS / 3; row++) {
        char line[48] = "";
        size_t length = 0;

        for (int32_t key = row * 3; key < row * 3 + 3; key++) {
            for (uint8_t n = 0; n < actionCount; n++) {
                if (choice_index(actions[n].key) != key || length >= sizeof(line) - 1) {
                    continue;
                }

                const int written = snprintf(line + length, sizeof(line) - length, "%s%c %s", length == 0 ? "" : " ",
                                             actions[n].key, actions[n].label);
                length += written > 0 ? (size_t) written : 0;
                length = length < sizeof(line) ? length : sizeof(line) - 1;
            }
        }

        if (length > 0) {
            screen.println(line);
        }
    }

    screen.update();
}

bool ValuePage::notifyCharacter(const char c) {
    const int32_t chosen = choice_index(c);

    for (uint8_t n = 0; chosen >= 0 && n < actionCount; n++) {
        if (choice_index(actions[n].key) == chosen) {
            LOG_STATUS("Value %s > %s", name, actions[n].label);
            actions[n].page->open(this);
            return false;
        }
    }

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
    startBrightness = M5Cardputer.Display.getBrightness();
    dayBrightness = startBrightness;
    nightBrightness = NIGHT_BRIGHTNESS;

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

void Screen::restoreFont() {
    const bool loaded = canvas->loadFont(NaviMono);
    canvas->setTextColor(TFT_WHITE, TFT_BLACK);
    canvas->setTextSize(1);
    canvas->setTextDatum(textdatum_t::top_left);

    if (!loaded) {
        LOG_ERROR("ER0612", "The font of the screen could not be loaded again");
    }
}

int32_t Screen::canvasHeight() const {
    return prompted ? PROMPTED_CANVAS_HEIGHT : FULL_CANVAS_HEIGHT;
}

// Only the canvas of the layout: the rest of the canvas is not used in it
// The characters of the first line shown, a UTF-8 sequence counting once
static size_t first_line_length(const char *text) {
    size_t length = 0;

    for (const char *at = text; *at != 0 && *at != '\n'; at++) {
        length += ((uint8_t) *at & 0xC0) == 0x80 ? 0 : 1;
    }

    return length;
}

// A page with help has a mark at the top right, where its first line leaves room
static constexpr size_t HELP_MARK_ROOM = 18;
static constexpr uint16_t HELP_MARK_COLOUR = TFT_CYAN;

void Screen::update() {
    const Page *shownPage = keys.current();
    const bool helped = shownPage != nullptr && shownPage != &helpPage && shownPage->helpText() != nullptr;

    if (helped && first_line_length(shown) <= HELP_MARK_ROOM) {
        canvas->setTextColor(HELP_MARK_COLOUR, TFT_BLACK);
        canvas->setTextDatum(textdatum_t::top_right);
        canvas->drawString("?", CANVAS_WIDTH - 1, 0);
        canvas->setTextDatum(textdatum_t::top_left);
        canvas->setTextColor(TFT_WHITE, TFT_BLACK);
    }

    logShown();
    push(CANVAS_LEFT, CANVAS_TOP, CANVAS_WIDTH, canvasHeight());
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
    push(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT);
}

void Screen::showFullScreen() {
    push(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT);
}

/*
 * By day the canvas as it is. At night each pixel red, as bright as the pixel's luma (ITU-R BT.601 weights): white
 * text full red, the colours of a chart told apart by their brightness. Row by row through a buffer, so that the
 * canvas keeps its day colours: converting it in place would convert again what a page draws on top of it
 */
void Screen::push(const int32_t x, const int32_t y, const int32_t width, const int32_t height) {
    if (!night) {
        M5Cardputer.Display.setClipRect(x, y, width, height);
        canvas->pushSprite(x, y);
        M5Cardputer.Display.clearClipRect();
        return;
    }

    // The canvas holds RGB565 with its bytes swapped, as the display takes it
    const auto *pixels = (const uint16_t *) canvas->getBuffer();

    if (pixels == nullptr) {
        return;
    }

    static uint16_t row[DISPLAY_WIDTH];
    M5Cardputer.Display.startWrite();

    for (int32_t line = 0; line < height; line++) {
        const uint16_t *from = pixels + line * DISPLAY_WIDTH;

        for (int32_t column = 0; column < width; column++) {
            const uint16_t swapped = from[column];
            const uint16_t pixel = (uint16_t) ((swapped >> 8) | (swapped << 8));
            const uint32_t red = ((pixel >> 11) & 0x1F) << 3;
            const uint32_t green = ((pixel >> 5) & 0x3F) << 2;
            const uint32_t blue = (pixel & 0x1F) << 3;
            const uint32_t luma = (77 * red + 150 * green + 29 * blue) >> 8;
            const bool orange = red == 0 && green == 0 && blue > 0;
            const uint32_t bright = orange ? blue : luma;
            const uint32_t hint = orange ? bright / 4 : 0;
            const uint16_t shown = (uint16_t) (((bright >> 3) << 11) | ((hint >> 2) << 5));
            row[column] = (uint16_t) ((shown >> 8) | (shown << 8));
        }

        M5Cardputer.Display.pushImage(x, y + line, width, 1, (const lgfx::swap565_t *) row);
    }

    M5Cardputer.Display.endWrite();
}

uint16_t Screen::nightOrange(const uint8_t brightness) {
    return (uint16_t) (brightness >> 3);
}

void Screen::setBrightness(const uint8_t day, const uint8_t nightLevel) {
    // Below the lowest step nothing shows: a level kept from before the steps began there is raised to it
    const uint8_t lowest = BRIGHTNESS_STEPS[0];
    dayBrightness = day == 0 ? startBrightness : day < lowest ? lowest : day;
    nightBrightness = nightLevel == 0 ? NIGHT_BRIGHTNESS : nightLevel < lowest ? lowest : nightLevel;
    M5Cardputer.Display.setBrightness(brightness());
}

/*
 * From the first step at or above the level: down one step from there, up to it if the level lies between steps, as
 * the default by day may, else one step on
 */
uint8_t Screen::stepBrightness(const int32_t step) {
    uint8_t &level = night ? nightBrightness : dayBrightness;
    int32_t at = 0;

    while (at < BRIGHTNESS_STEP_COUNT - 1 && BRIGHTNESS_STEPS[at] < level) {
        at++;
    }

    const int32_t wanted = BRIGHTNESS_STEPS[at] > level && step > 0 ? at : at + step;
    const int32_t to = wanted < 0 ? 0 : wanted >= BRIGHTNESS_STEP_COUNT ? BRIGHTNESS_STEP_COUNT - 1 : wanted;
    level = BRIGHTNESS_STEPS[to];
    M5Cardputer.Display.setBrightness(level);
    return level;
}

void Screen::setNight(const bool on) {
    night = on;
    M5Cardputer.Display.setBrightness(brightness());
    M5Cardputer.Display.setTextColor(night ? NIGHT_TEXT_COLOUR : TFT_WHITE, TFT_BLACK);
    laidOut = false;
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

    // A command, not a key: it reads the rest of its line itself
    if (c == 0x10 && serialCommand != nullptr) {
        serialCommand();
        return;
    }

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
    // Opt: the page's help, or the start where it has none, as from the help itself
    const bool helpAsked = keys.opt && listener != nullptr && listener != &screen.helpPage;
    const char *help = helpAsked ? listener->helpText() : nullptr;

    if (help != nullptr) {
        LOG_STATUS("Help: %s", listener->name);
        screen.helpPage.show(listener, help);
        return;
    }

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


// ************** Coordinates

// A latitude or longitude as shown, 39°33.6' N, rounded to the tenth of a minute
static void format_coordinate(char *text, const size_t size, const double value, const char positive,
                              const char negative, const bool wide) {
    const long tenths = lround(fabs(value) * 600);
    snprintf(text, size, wide ? "%03ld°%02ld.%ld' %c" : "%02ld°%02ld.%ld' %c", tenths / 600, tenths / 10 % 60,
             tenths % 10, value < 0 ? negative : positive);
}

const char *CoordinateInput::pattern() const {
    return wide ? "ddd'dd.d'H" : "dd'dd.d'H";
}

// The reference in the pattern, for / to copy from
void CoordinateInput::formatReference(char *text, const size_t size) const {
    const long tenths = lround(fabs(reference) * 600);
    snprintf(text, size, wide ? "%03ld'%02ld.%ld'%c" : "%02ld'%02ld.%ld'%c", tenths / 600 % 1000, tenths / 10 % 60,
             tenths % 10, reference < 0 ? negative : positive);
}

void CoordinateInput::enter() {
    decimal = false;
    proposed = false;
    problem = nullptr;

    InputBase::enter();
}

void CoordinateInput::printQuestion() {
    char text[24];

    screen.println(question);

    if (hasReference) {
        format_coordinate(text, sizeof(text), reference, positive, negative, wide);
        screen.printf("Origin %s\n", text);
    }

    screen.println(wide ? "ddd'mm.m'E, or d.ddd" : "dd'mm.m'N, or d.ddd");

    if (proposed) {
        // As the date shows it: what was typed, then what it is
        format_coordinate(text, sizeof(text), proposal, positive, negative, wide);
        screen.printf("%s is\n", proposalTyped);
        screen.printf("%s\n", text);
        screen.println("Enter: take it");
        return;
    }

    if (hasReference) {
        screen.println("▶ repeats a digit");
    }

    if (problem != nullptr) {
        screen.println(problem);
    }
}

// Every key is put in here, not by the keyboard
bool CoordinateInput::notifyCharacter(const char c) {
    const char *typed = keys.text();
    const size_t length = strlen(typed);
    const char upper = (char) toupper(c);
    const bool letter = upper == positive || upper == negative;
    const bool digit = c >= '0' && c <= '9';
    const size_t degreeDigits = wide ? 3 : 2;

    // Typing again: the value shown goes
    if (proposed) {
        proposed = false;
        draw();
    }

    // Decimal degrees: a - first, or a . in the degrees, or in place of the ' put in after them
    if (!decimal && length == degreeDigits + 1 && c == '.') {
        char swapped[INPUT_MAX_LENGTH + 1] = {};
        memcpy(swapped, typed, degreeDigits);
        swapped[degreeDigits] = '.';
        keys.setText(swapped);
        decimal = true;
        return false;
    }

    if (!decimal && ((c == '-' && length == 0) || (c == '.' && length > 0 && length <= degreeDigits))) {
        decimal = true;
        keys.append(c);
        return false;
    }

    if (decimal) {
        if ((digit || (c == '.' && strchr(typed, '.') == nullptr)) && length < INPUT_MAX_LENGTH) {
            keys.append(c);
        }

        if (letter) {
            keys.append(upper);
            finish(keys.text());
        }

        return false;
    }

    const char *shape = pattern();

    // A separator missing, as after the decimal point was taken back: put in first
    if (length < strlen(shape) && shape[length] != 'd' && shape[length] != 'H') {
        afterTyped();
        return notifyCharacter(c);
    }

    if (length >= strlen(shape)) {
        return false;
    }

    char referenceText[16] = {};
    formatReference(referenceText, sizeof(referenceText));
    const bool repeated = c == '/' && hasReference;

    // The hemisphere: its letter, or the reference's
    if (shape[length] == 'H') {
        if (letter || repeated) {
            keys.append(letter ? upper : referenceText[length]);
            finish(keys.text());
        }

        return false;
    }

    // The field the next digit goes in, and the separator after it
    size_t start = length;

    while (start > 0 && shape[start - 1] == 'd') {
        start--;
    }

    size_t end = length;

    while (shape[end] == 'd') {
        end++;
    }

    const bool closedEarly = c == shape[end] && (c == '\'' || c == '.') && length > start;

    if (closedEarly) {
        // The digits typed are the whole field: zeros before them
        char padded[INPUT_MAX_LENGTH + 1] = {};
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
        afterTyped();
    }

    return false;
}

// After a field's last digit, its separator
void CoordinateInput::afterTyped() {
    const char *shape = pattern();
    size_t length = strlen(keys.text());

    while (shape[length] != '\0' && shape[length] != 'd' && shape[length] != 'H') {
        keys.append(shape[length]);
        length++;
    }
}

// The keyboard takes back the last character after this: a separator goes here, so that its digit goes with it; the
// character that made it decimal, and it is degrees and minutes again
void CoordinateInput::notifyDel() {
    const char *typed = keys.text();
    const size_t length = strlen(typed);

    if (length == 0) {
        return;
    }

    if (decimal) {
        const char last = typed[length - 1];
        decimal = !(last == '-' || (last == '.' && typed[0] != '-'));
        return;
    }

    const char *shape = pattern();

    if (shape[length - 1] == 'd' || shape[length - 1] == 'H') {
        return;
    }

    char shorter[INPUT_MAX_LENGTH + 1] = {};
    memcpy(shorter, typed, length - 1);
    keys.setText(shorter);
}

// The rest from the reference; on an empty prompt, the normalised value shown, else the reference, else nothing
void CoordinateInput::notifyEnter() {
    const char *typed = keys.text();
    const size_t length = strlen(typed);
    const size_t full = strlen(pattern());

    if (length == 0) {
        if (proposed) {
            take(proposal);
        } else if (hasReference) {
            take(reference);
        }

        return;
    }

    if (decimal || length >= full) {
        finish(typed);
        return;
    }

    if (!hasReference) {
        problem = "Not all typed";
        draw();
        return;
    }

    char referenceText[16] = {};
    formatReference(referenceText, sizeof(referenceText));
    char completed[INPUT_MAX_LENGTH + 1] = {};
    memcpy(completed, typed, length);
    strncpy(completed + length, referenceText + length, INPUT_MAX_LENGTH - length);
    keys.setText(completed);
    finish(keys.text());
}

// The value: past 60 minutes, or 180 degrees of longitude, shown for Enter to take; past 90 of latitude, asked again
void CoordinateInput::finish(const char *text) {
    double value = 0;
    bool changed = false;

    if (decimal) {
        char *end = nullptr;
        value = strtod(text, &end);
        const char hemisphere = end != nullptr ? *end : 0;
        const bool read = end != text && (hemisphere == 0 || hemisphere == positive || hemisphere == negative);

        if (!read) {
            problem = "Not a number";
            keys.clearPrompt();
            decimal = false;
            draw();
            return;
        }

        value = hemisphere == negative ? -fabs(value) : value;
    } else {
        const size_t degreeDigits = wide ? 3 : 2;
        const long whole = strtol(text, nullptr, 10);
        const long minutes = (text[degreeDigits + 1] - '0') * 10 + (text[degreeDigits + 2] - '0');
        const long tenth = text[degreeDigits + 4] - '0';
        const char hemisphere = text[degreeDigits + 6];

        changed = minutes >= 60;
        value = (whole + (minutes + tenth / 10.0) / 60) * (hemisphere == negative ? -1 : 1);
    }

    if (!wide && fabs(value) > 90) {
        problem = "Not a latitude, 0-90";
        keys.clearPrompt();
        decimal = false;
        draw();
        return;
    }

    if (wide && (value > 180 || value <= -180)) {
        value = fmod(fmod(value + 180, 360) + 360, 360) - 180;
        value = value == -180 ? 180 : value;
        changed = true;
    }

    if (changed) {
        strncpy(proposalTyped, text, sizeof(proposalTyped) - 1);
        proposed = true;
        proposal = value;
        problem = nullptr;
        decimal = false;
        keys.clearPrompt();
        draw();
        return;
    }

    take(value);
}

void CoordinateInput::take(const double value) {
    degrees = value;
    decimal = false;
    proposed = false;
    problem = nullptr;
    keys.clearPrompt();
    accept();
}


// ************** Fields

static constexpr size_t FIELDS_TEXT_LENGTH = 16;

void FieldsInput::enter() {
    invalid = false;
    proposed = false;

    InputBase::enter();
}

void FieldsInput::printQuestion() {
    if (context[0] != '\0') {
        screen.println(context);
    }

    screen.println(question);
    printReference();

    if (proposed) {
        printProposal(proposalTyped);
        return;
    }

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

    // Typing again: the value shown goes
    if (proposed) {
        proposed = false;
        draw();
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

// The rest from the reference; on an empty prompt, the normalised value shown, else the whole reference
void FieldsInput::notifyEnter() {
    if (proposed && keys.text()[0] == '\0') {
        proposed = false;
        accept();
        return;
    }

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

    const bool changed = normalise();

    if (!valid()) {
        LOG_ERROR("ER0610", "Not valid: %s", typed);
        invalid = true;
        keys.clearPrompt();
        draw();
        return;
    }

    // Carried: shown, for Enter to take
    if (changed) {
        invalid = false;
        proposed = true;
        strncpy(proposalTyped, typed, sizeof(proposalTyped) - 1);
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

void TimeInput::enter() {
    daysCarried = 0;
    FieldsInput::enter();
}

void TimeInput::printReference() const {
    screen.printf("%s: %02lu:%02lu:%02lu\n", referenceLabel, (unsigned long) reference.hour,
                  (unsigned long) reference.minute, (unsigned long) reference.second);
    screen.printf("Date: %04lu-%02lu-%02lu %s\n", (unsigned long) reference.year, (unsigned long) reference.month,
                  (unsigned long) reference.day, weekday_name(reference.year, reference.month, reference.day));
}

bool TimeInput::valid() const {
    return hour() <= 23 && minute() <= 59 && second() <= 59;
}

// Seconds into minutes into hours into days
bool TimeInput::normalise() {
    const uint32_t total = (fields[0] * 60 + fields[1]) * 60 + fields[2];
    const bool changed = fields[0] > 23 || fields[1] > 59 || fields[2] > 59;

    daysCarried = total / 86400;
    fields[0] = total % 86400 / 3600;
    fields[1] = total % 3600 / 60;
    fields[2] = total % 60;
    return changed;
}

void TimeInput::printProposal(const char *typed) const {
    screen.printf("%s is %02lu:%02lu:%02lu\n", typed, (unsigned long) fields[0], (unsigned long) fields[1],
                  (unsigned long) fields[2]);
    screen.printf(daysCarried == 0 ? "Enter: take it\n" : "Enter: take it, +%lu d\n", (unsigned long) daysCarried);
}


void DateInput::formatReference(char *text, const size_t size) const {
    snprintf(text, size, "%04lu-%02lu-%02lu", (unsigned long) (reference.year % 10000),
             (unsigned long) (reference.month % 100), (unsigned long) (reference.day % 100));
}

void DateInput::printReference() const {
    screen.printf("%s: %04lu-%02lu-%02lu %s\n", referenceLabel, (unsigned long) reference.year,
                  (unsigned long) reference.month, (unsigned long) reference.day,
                  weekday_name(reference.year, reference.month, reference.day));
}

// Normalised, a date in the calendar: the years the device's data can reach
bool DateInput::valid() const {
    return year() >= 1900 && year() <= 2199;
}

bool DateInput::normalise() {
    return normalise_date(&fields[0], &fields[1], &fields[2]);
}

void DateInput::printProposal(const char *typed) const {
    screen.printf("%s is\n", typed);
    screen.printf("%04lu-%02lu-%02lu %s\n", (unsigned long) fields[0], (unsigned long) fields[1],
                  (unsigned long) fields[2], weekday_name(fields[0], fields[1], fields[2]));
    screen.println("Enter: take it");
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
        screen.printf("%c: %s\n", choice_key(n), choices[n]);
    }
}

bool ChoiceInput::notifyCharacter(const char c) {
    if (skipKey(c)) {
        return false;
    }

    const int32_t index = choice_index(c);

    if (index < 0 || (uint32_t) index >= count) {
        return false;
    }

    chosen = (uint32_t) index;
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



// ************** Wizards

void PointWizard::enter() {
    position_coords position = {};
    const bool known = reference(&position);
    latitudeInput.hasReference = known;
    latitudeInput.reference = position.latitude;
    longitudeInput.hasReference = known;
    longitudeInput.reference = position.longitude;

    state = LATITUDE;
    latitudeInput.open(this);
}

bool PointWizard::reference(position_coords *position) const {
    (void) position;
    return false;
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
        screen.printf("%s %s\n", currentLabel(), text);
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
