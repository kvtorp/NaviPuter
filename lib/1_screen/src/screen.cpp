#include <stdlib.h>
#include <stdint.h>
#include "screen.h"
#include <Arduino.h>
#include <Regexp.h>
#include <M5Cardputer.h>


int getSign(const char *buffer, const int len) {
    if (len == 0)
        return 1;

    switch (buffer[0]) {
        case '-':
        case 'S':
        case 's':
        case 'W':
        case 'w':
            return -1;

        case 'N':
        case 'n':
        case 'E':
        case 'e':
            return 1;
    }

    return 0;
}

double getIntegerPart(const char *buffer, const int len) {
    int result = 0;

    for (int i = 0; i < len; i++) {
        result = 10 * result + (buffer[i] - '0');
    }

    return (double) result;
}

uint32_t getInteger(const char *buffer, const int len) {
    uint32_t result = 0;

    for (int i = 0; i < len; i++) {
        result = 10 * result + (buffer[i] - '0');
    }

    return result;
}

double getFractionPart(const char *buffer, const int len) {
    double result = 0;

    for (int i = len - 1; i >= 0; i--) {
        result = (result + (buffer[i] - '0')) / 10.0;
    }

    return result;
}


KeyboardListener::KeyboardListener(const char *n) {
    name = n;
}

void KeyboardListener::setParent(KeyboardListener *p) {
    parent = p;
}

KeyboardListener *KeyboardListener::addSubMenu(KeyboardListener *kl) {
    if (menuEntries >= 6)
        return kl;

    kl->setParent(this);
    subMenus[menuEntries] = kl;
    menuEntries++;

    return kl;
}


Screen::Screen() {
}

void Screen::init(M5Canvas *c) {
    M5Cardputer.Display.setRotation(1);
    M5Cardputer.Display.setTextSize(1);
    drawFrame();
    M5Cardputer.Display.setFont(&fonts::FreeMono9pt7b);

    //  Serial.println(M5Cardputer.Display.width());
    //  Serial.println(M5Cardputer.Display.height());

    canvas = c;

    canvas->setFont(&fonts::FreeMono9pt7b);
    canvas->setTextSize(1);
    canvas->createSprite(M5Cardputer.Display.width() - 4,
                         M5Cardputer.Display.height() - 29);
    canvas->setTextScroll(true);
}

void Screen::printPosition(const position_coords position) {
    double angle = position.latitude;
    int degreesPart = 0;
    int minutesPart = 0;
    int minutesFractionPart = 0;
    char cardinalDirection = ' ';

    if (angle < 0) {
        cardinalDirection = 'S';
        angle = -angle;
    } else {
        cardinalDirection = 'N';
    }

    degreesPart = angle;
    angle = 60.0 * (angle - degreesPart) + 0.05;

    minutesPart = angle;
    angle = 10.0 * (angle - minutesPart);

    // Rounding might have pushed the minutes to a full degree
    if (minutesPart > 59) {
        degreesPart += 1;
        minutesPart -= 60;
    }

    minutesFractionPart = angle;

    canvas->printf("%02d'%02d.%01d %c", degreesPart, minutesPart, minutesFractionPart, cardinalDirection);
    canvas->println();

    angle = position.longitude;
    degreesPart = 0;
    minutesPart = 0;
    minutesFractionPart = 0;
    cardinalDirection = ' ';

    if (angle < 0) {
        cardinalDirection = 'W';
        angle = -angle;
    } else {
        cardinalDirection = 'E';
    }

    degreesPart = angle;
    angle = 60.0 * (angle - degreesPart) + 0.05;

    minutesPart = angle;
    angle = 10.0 * (angle - minutesPart);

    // Rounding might have pushed the minutes to a full degree
    if (minutesPart > 59) {
        degreesPart += 1;
        minutesPart -= 60;
    }

    minutesFractionPart = angle;

    canvas->printf("%03d'%02d.%01d %c", degreesPart, minutesPart, minutesFractionPart, cardinalDirection);
    canvas->println();
}

void Screen::printScalar(const double scalar) {
    canvas->printf("%.1f", scalar);
    canvas->println();
}

void Screen::printTime(const int hours, const int minutes) {
    canvas->printf("%d:%02d", hours, minutes);
    canvas->println();
}

void Screen::clearScreen() {
    canvas->deleteSprite();
    canvas->createSprite(
        M5Cardputer.Display.width() - 4,
        M5Cardputer.Display.height() - 29);
    canvas->setCursor(0, 0);
}

void Screen::update() {
    canvas->pushSprite(2, 2);
}

void Screen::drawFrame() {
    M5Cardputer.Display.drawRect(0, M5Cardputer.Display.height() - 23, M5Cardputer.Display.width(),
                                 M5Cardputer.Display.height() - 24, GREEN);
}

void Screen::clearFullScreen() {
    canvas->deleteSprite();
    canvas->createSprite(M5Cardputer.Display.width(), M5Cardputer.Display.height());
    canvas->setCursor(0, 0);
}

void Screen::updateFullScreen() {
    canvas->pushSprite(0, 0);
}

void Screen::restoreLayout() {
    M5Cardputer.Display.fillScreen(BLACK);
    drawFrame();
    clearScreen();
}


void KeyboardInput::prompt() {
    buffer[length] = 0;
    buffer[length + 1] = '0';
    M5Cardputer.Display.fillRect(
        0, M5Cardputer.Display.height() - 20,
        M5Cardputer.Display.width(), 20,
        BLACK);
    M5Cardputer.Display.drawString(">", 0, M5Cardputer.Display.height() - 20);
    M5Cardputer.Display.drawString(buffer, 12, M5Cardputer.Display.height() - 20);
}

void KeyboardInput::update() {
    boolean promptUpdated = false;

    if (!M5Cardputer.Keyboard.isChange())
        return;

    if (!M5Cardputer.Keyboard.isPressed())
        return;

    Keyboard_Class::KeysState status = M5Cardputer.Keyboard.keysState();

    if (status.opt || !listener) {
        root->display();
        return;
    }

    if (status.tab) {
        listener->notifyTab();
    }

    if (status.del) {
        listener->notifyDel();

        if (length > 0) {
            length--;
            buffer[length] = '\0';
            promptUpdated = true;
        }
    }

    if (status.enter) {
        listener->notifyEnter();
    }

    for (char i: status.word) {
        if (capsLocked && i >= 'a' && i <= 'z') {
            i = i - 'a' + 'A';
        }

        switch (i) {
            case '`':
                listener->notifyEsc();
                break;

            default:

                if (length < 20 && listener->notifyCharacter(i)) {
                    buffer[length] = i;
                    length++;
                    buffer[length] = '\0';
                    promptUpdated = true;
                }
        }
    }

    if (promptUpdated) {
        prompt();
    }
}

void KeyboardInput::clearPrompt() {
    length = 0;
    prompt();
}

int KeyboardInput::getInputAsInt() {
    if (length == 0) return 0;

    buffer[length] = '\0';

    return atoi(buffer);
}


double KeyboardInput::getInputAsDouble() {
    char *endpoint;

    if (length == 0) return 0;

    buffer[length] = '\0';

    return strtod(buffer, &endpoint);
}


double KeyboardInput::getInputAsAngle() {
    double result = ANGLE_INVALID;
    MatchState ms;
    char matchResult = 0;

    buffer[length] = '\0';

    ms.Target(buffer, length);

    //  -66.666666 or 66.66666
    matchResult = ms.Match("^(%-?)(%d+)%.(%d+)");
    if (matchResult > 0) {
        result = getIntegerPart(ms.capture[1].init, ms.capture[1].len);
        result += getFractionPart(ms.capture[2].init, ms.capture[2].len);
        result *= getSign(ms.capture[0].init, ms.capture[0].len);

        return result;
    }

    //  66'40'S or 66'40'N
    matchResult = ms.Match("^(%d+)%'(%d+)%'([NSEWnsew])");
    if (matchResult > 0) {
        result = getIntegerPart(ms.capture[1].init, ms.capture[1].len);
        result = result / 60.0;
        result += getIntegerPart(ms.capture[0].init, ms.capture[0].len);
        result *= getSign(ms.capture[2].init, ms.capture[2].len);

        return result;
    }

    //  66'40.0'S or 66'40.0'N
    matchResult = ms.Match("^(%d+)%'(%d+)%.(%d+)%'([NSEWnsew])");
    if (matchResult > 0) {
        result = getFractionPart(ms.capture[2].init, ms.capture[2].len);
        result += getIntegerPart(ms.capture[1].init, ms.capture[1].len);
        result = result / 60.0;
        result += getIntegerPart(ms.capture[0].init, ms.capture[0].len);
        result *= getSign(ms.capture[3].init, ms.capture[3].len);

        return result;
    }

    //  66'40'0'S or 66'40'0'N
    matchResult = ms.Match("^(%d+)%'(%d+)%'(%d+)%'([NSEWnsew])");
    if (matchResult > 0) {
        result = getIntegerPart(ms.capture[2].init, ms.capture[2].len);
        result = result / 60.0;
        result += getIntegerPart(ms.capture[1].init, ms.capture[1].len);
        result = result / 60.0;
        result += getIntegerPart(ms.capture[0].init, ms.capture[0].len);
        result *= getSign(ms.capture[3].init, ms.capture[3].len);

        return result;
    }

    //  66'40'0.0'S or 66'40'0.0'N
    matchResult = ms.Match("^(%d+)%'(%d+)%'(%d+)%.(%d+)%'([NSEWnsew])");
    if (matchResult > 0) {
        result = getFractionPart(ms.capture[3].init, ms.capture[3].len);
        result += getIntegerPart(ms.capture[2].init, ms.capture[2].len);
        result = result / 60.0;
        result += getIntegerPart(ms.capture[1].init, ms.capture[1].len);
        result = result / 60.0;
        result += getIntegerPart(ms.capture[0].init, ms.capture[0].len);
        result *= getSign(ms.capture[4].init, ms.capture[4].len);

        return result;
    }

    return result;
}

bool KeyboardInput::getInputAs3Ints(uint32_t *i1, uint32_t *i2, uint32_t *i3) {
    MatchState ms;
    char matchResult = 0;

    buffer[length] = '\0';

    ms.Target(buffer, length);

    //  12-34-56
    matchResult = ms.Match("^(%d+)%-(%d+)%-(%d+)");
    if (matchResult > 0) {
        *i1 = getInteger(ms.capture[0].init, ms.capture[0].len);
        *i2 = getInteger(ms.capture[1].init, ms.capture[1].len);
        *i3 = getInteger(ms.capture[2].init, ms.capture[2].len);

        return true;
    }

    return false;
}


void KeyboardInput::setListener(KeyboardListener *kl) {
    listener = kl;
}

void KeyboardInput::setRootListener(KeyboardListener *rl) {
    root = rl;
}

void KeyboardInput::lockCaps() {
    capsLocked = true;
}

void KeyboardInput::unlockCaps() {
    capsLocked = false;
}


// ************** MenuBase
void MenuBase::display() {
    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    printPage();
    screen.update();
}

void MenuBase::notifyEsc() {
    parent->display();
}

void MenuBase::notifyTab() {
}

void MenuBase::notifyDel() {
}

void MenuBase::notifyEnter() {
}

void MenuBase::printPage() {
    for (uint32_t i = 0; i < menuEntries; i++) {
        screen.canvas->print((i + 1));
        screen.canvas->print(": ");
        screen.canvas->println(subMenus[i]->name);
    }
}

bool MenuBase::notifyCharacter(const char c) {
    const int sm = c - '1';

    if (sm < 0 || sm >= menuEntries) {
        // Not a menu entry
        return false;
    }

    LOG_STATUS("Menu %s > %s", name, subMenus[sm]->name);
    subMenus[sm]->display();

    return false;
}


void Message::setMessage(const char *msg) {
    message = msg;
}

void Message::setPosition(const position_coords *pos) {
    printPosition = pos != nullptr;
    positionToPrint = printPosition ? *pos : position_coords{};
}

void Message::setScalar(const double *scalar) {
    printScalar = scalar != nullptr;
    scalarToPrint = printScalar ? *scalar : 0;
}

void Message::setDate(timepoint_t d) {
    timepoint = d;
    printDate = true;
}

void Message::setTime(timepoint_t t) {
    timepoint = t;
    printTime = true;
}

void Message::setParent(KeyboardListener *p) {
    parent = p;
}

void Message::display() {
    keys.setListener(this);

    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println(message);
    if (printPosition) screen.printPosition(positionToPrint);
    if (printScalar) screen.printScalar(scalarToPrint);
    if (printDate) {
        screen.canvas->print(timepoint.year);
        screen.canvas->print("-");
        if (timepoint.month < 10) {
            screen.canvas->print("0");
        }
        screen.canvas->print(timepoint.month);
        screen.canvas->print("-");
        if (timepoint.day < 10) {
            screen.canvas->print("0");
        }
        screen.canvas->println(timepoint.day);
    }
    if (printTime) {
        if (timepoint.hour < 10) {
            screen.canvas->print("0");
        }
        screen.canvas->print(timepoint.hour);
        screen.canvas->print(":");
        if (timepoint.minute < 10) {
            screen.canvas->print("0");
        }
        screen.canvas->print(timepoint.minute);
        screen.canvas->print(":");
        if (timepoint.second < 10) {
            screen.canvas->print("0");
        }
        screen.canvas->println(timepoint.second);
    }

    screen.update();

    printPosition = false;
    printScalar = false;
    printTime = false;
    printDate = false;
}

bool Message::notifyCharacter(const char c) {
    parent->display();
    return false;
}

void Message::notifyEsc() {
    parent->display();
}

void Message::notifyTab() {
    parent->display();
}

void Message::notifyDel() {
    parent->display();
}

void Message::notifyEnter() {
    parent->display();
}


void LongitudeInput::setParent(KeyboardListener *p) {
    parent = p;
}

void LongitudeInput::display() {
    longitude = 0;
    set = false;

    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Enter Longitude");
    screen.update();
}

bool LongitudeInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '-' || c == '\'' || c == '.' || c == 'E' || c == 'W' || c == 'e' || c == 'w';
}

void LongitudeInput::notifyEsc() {
    parent->display();
}

void LongitudeInput::notifyTab() {
}

void LongitudeInput::notifyDel() {
}


void LongitudeInput::notifyEnter() {
    longitude = keys.getInputAsAngle();
    keys.clearPrompt();
    set = (longitude != ANGLE_INVALID);

    parent->display();
}


void LatitudeInput::setParent(KeyboardListener *p) {
    parent = p;
}

void LatitudeInput::display() {
    latitude = 0;
    set = false;

    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Enter Latitude");
    screen.update();
}

bool LatitudeInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '-' || c == '\'' || c == '.' || c == 'N' || c == 'S' || c == 'n' || c == 's';
}

void LatitudeInput::notifyEsc() {
    parent->display();
}

void LatitudeInput::notifyTab() {
}

void LatitudeInput::notifyDel() {
}


void LatitudeInput::notifyEnter() {
    latitude = keys.getInputAsAngle();
    keys.clearPrompt();
    set = (latitude != ANGLE_INVALID);

    parent->display();
}


bool CalculationBase::notifyCharacter(const char c) {
    parent->display();

    return false;
}

void CalculationBase::notifyEsc() {
    parent->display();
}

void CalculationBase::notifyTab() {
    parent->display();
}

void CalculationBase::notifyDel() {
    parent->display();
}

void CalculationBase::notifyEnter() {
    parent->display();
}


void TimeInput::display() {
    hours = 0;
    minutes = 0;
    seconds = 0;
    set = false;

    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Enter UTC time");
    screen.canvas->println("hh-mm-ss, 24h format");
    screen.update();
}

bool TimeInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '-';
}

void TimeInput::notifyEsc() {
    parent->display();
}

void TimeInput::notifyTab() {
}

void TimeInput::notifyDel() {
}


void TimeInput::notifyEnter() {
    set = keys.getInputAs3Ints(&hours, &minutes, &seconds);
    keys.clearPrompt();

    parent->display();
}

void DateInput::display() {
    year = 0;
    month = 0;
    day = 0;
    set = false;

    keys.setListener(this);
    keys.clearPrompt();

    screen.clearScreen();
    screen.canvas->println("Enter date");
    screen.canvas->println("yyyy-mm-dd");
    screen.update();
}

bool DateInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '-';
}

void DateInput::notifyEsc() {
    parent->display();
}

void DateInput::notifyTab() {
}

void DateInput::notifyDel() {
}


void DateInput::notifyEnter() {
    set = keys.getInputAs3Ints(&year, &month, &day);
    keys.clearPrompt();

    parent->display();
}


Screen screen;
KeyboardInput keys;


// Wizards

bool WizardBase::notifyCharacter(const char c) {
    parent->display();
    return false;
}


void WizardBase::notifyEsc() {
    parent->display();
}


void WizardBase::notifyTab() {
    parent->display();
}


void WizardBase::notifyDel() {
    parent->display();
}


void WizardBase::notifyEnter() {
    parent->display();
}


PointWizard::PointWizard(const char *n) : WizardBase(n) {
    latIn = new LatitudeInput();
    lonIn = new LongitudeInput();

    latIn->setParent(this);
    lonIn->setParent(this);

    state = LATITUDE;
}


void PointWizard::setParent(KeyboardListener *p) {
    parent = p;
    state = LATITUDE;
}


void PointWizard::display() {
    switch (state) {
        case LATITUDE:
            latIn->display();
            state = LONGITUDE;
            break;

        case LONGITUDE:
            // Esc, or not an angle: nothing is set, back where the wizard was chosen
            if (!latIn->set) {
                state = LATITUDE;
                parent->display();
                break;
            }

            lonIn->display();
            state = DONE;
            break;

        case DONE:
            // Back to the start, so that the next time this wizard is chosen it asks again
            state = LATITUDE;

            if (!lonIn->set) {
                parent->display();
                break;
            }

            done();
            break;
    }
}


void ScalarWizard::setParent(KeyboardListener *p) {
    parent = p;
}


bool ScalarWizard::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '.';
}


void ScalarWizard::notifyTab() {
}


void ScalarWizard::notifyDel() {
}


void ScalarWizard::notifyEnter() {
    input = keys.getInputAsDouble();
    done();
}
