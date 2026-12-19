#include "device_ui.h"
#include <M5Cardputer.h>
#include <string.h>

// The text as large as fits: up to this many lines, the bottom row kept for the hint
static constexpr int MOST_LINES = 3;
static constexpr int32_t MARGIN = 6;
static constexpr int32_t HINT_HEIGHT = 14;
static constexpr float LARGEST_SIZE = 2.5f;

// Flashing, to catch the eye from across the room, then held
static constexpr int FLASHES = 4;
static constexpr uint32_t FLASH_MS = 250;
static constexpr uint8_t FULL_BACKLIGHT = 255;
// A beep with each flash, when called with sound
static constexpr float BEEP_HZ = 2000.0f;
static constexpr uint32_t BEEP_MS = 150;

static constexpr uint16_t LETTERS = TFT_YELLOW;
static constexpr uint16_t BACKGROUND = TFT_BLACK;

void AttentionScreen::show(const char *said, const bool sound) {
    beeping = sound;
    const bool blank = said == nullptr || said[0] == '\0';
    strncpy(text, blank ? "ATTENTION" : said, sizeof(text) - 1);
    text[sizeof(text) - 1] = '\0';

    // A second call while this one is shown: shown again, over the same page
    if (keys.current() == this) {
        enter();
        return;
    }

    open(keys.current());
}

void AttentionScreen::draw(const uint16_t letters, const uint16_t background) {
    M5Canvas *canvas = screen.canvas;
    const char *lines[MOST_LINES] = {};
    size_t lengths[MOST_LINES] = {};
    int count = 0;

    for (const char *start = text; count < MOST_LINES; count++) {
        const char *bar = strchr(start, '|');
        lines[count] = start;
        lengths[count] = bar == nullptr ? strlen(start) : (size_t) (bar - start);

        if (bar == nullptr) {
            count++;
            break;
        }

        start = bar + 1;
    }

    screen.clearFullScreen();
    canvas->fillSprite(background);
    canvas->setFont(&fonts::FreeSansBold24pt7b);
    canvas->setTextColor(letters, background);
    canvas->setTextDatum(textdatum_t::middle_center);

    const int32_t width = canvas->width() - 2 * MARGIN;
    const int32_t lineHeight = (canvas->height() - HINT_HEIGHT) / count;

    for (int n = 0; n < count; n++) {
        char line[sizeof(text)] = {};
        memcpy(line, lines[n], lengths[n]);
        canvas->setTextSize(1.0f);
        const int32_t across = canvas->textWidth(line);
        const float byWidth = across > 0 ? (float) width / (float) across : LARGEST_SIZE;
        const float byHeight = (float) lineHeight / (float) canvas->fontHeight();
        const float size = byWidth < byHeight ? byWidth : byHeight;
        canvas->setTextSize(size < LARGEST_SIZE ? size : LARGEST_SIZE);
        canvas->drawString(line, canvas->width() / 2, lineHeight * n + lineHeight / 2);
    }

    canvas->setFont(&fonts::Font0);
    canvas->setTextSize(1.0f);
    canvas->setTextDatum(textdatum_t::bottom_center);
    canvas->drawString("Any key", canvas->width() / 2, canvas->height() - 2);

    screen.showFullScreen();
    screen.restoreFont();
}

void AttentionScreen::enter() {
    LOG_STATUS("Attention: %s%s", text, beeping ? ", with sound" : "");
    M5Cardputer.Display.setBrightness(FULL_BACKLIGHT);

    for (int n = 0; n < FLASHES; n++) {
        if (beeping) {
            M5Cardputer.Speaker.tone(BEEP_HZ, BEEP_MS);
        }

        draw(BACKGROUND, LETTERS);
        delay(FLASH_MS);
        draw(LETTERS, BACKGROUND);
        delay(FLASH_MS);
    }
}

void AttentionScreen::leaveView() {
    M5Cardputer.Display.setBrightness(screen.brightness());
    screen.restoreLayout();
    leave();
}

// Any key acknowledges it
bool AttentionScreen::notifyCharacter(const char c) {
    (void) c;
    leaveView();
    return false;
}

void AttentionScreen::notifyTab() {
    leaveView();
}

void AttentionScreen::notifyDel() {
    leaveView();
}

void AttentionScreen::notifyEnter() {
    leaveView();
}
