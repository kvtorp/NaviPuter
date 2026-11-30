#ifndef NAVIPUTER_SCREEN_H
#define NAVIPUTER_SCREEN_H

#include <Arduino.h>
#include <M5GFX.h>
#include <basic_types.h>
#include <logging.h>

class KeyboardInput;
class KeyboardListener;

class KeyboardListener {
public:
    KeyboardListener(const char* n);

    virtual ~KeyboardListener() = default;

    virtual void setParent(KeyboardListener *p);

    virtual void display() = 0;

    virtual bool notifyCharacter(char c) = 0;

    virtual void notifyEsc() = 0;

    virtual void notifyTab() = 0;

    virtual void notifyDel() = 0;

    virtual void notifyEnter() = 0;

    KeyboardListener *addSubMenu(KeyboardListener *kl);

    const char* name;

protected:
    KeyboardListener *parent = nullptr;
    KeyboardListener *subMenus[6] = {};
    uint8_t menuEntries = 0;

};

class MenuBase : public KeyboardListener {
public:
    explicit MenuBase(const char *n)
        : KeyboardListener(n) {
    }

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

protected:
    virtual void printPage();
};

class CalculationBase : public KeyboardListener {
public:
    explicit CalculationBase(const char * n) : KeyboardListener(n) { }

    void display() override = 0;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

};

class Message : public KeyboardListener {
public:
    Message() : KeyboardListener("Message") { }

    void setMessage(const char *msg);

    // Copied, so it may be a temporary; nullptr shows none
    void setPosition(const position_coords *pos);

    // Copied, so it may be a temporary; nullptr shows none
    void setScalar(const double *scalar);

    void setDate(timepoint_t d);

    void setTime(timepoint_t d);

    void setParent(KeyboardListener *p) override;

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

private:
    const char *message = nullptr;
    position_coords positionToPrint{};
    bool printPosition = false;
    double scalarToPrint = 0;
    bool printScalar = false;
    timepoint_t timepoint{};
    bool printTime = false;
    bool printDate = false;
};


class Screen {
public:
    Screen();

    M5Canvas *canvas = nullptr;
    Message message;

    void init(M5Canvas *c);

    void printPosition(position_coords position);

    void printScalar(double scalar);

    void printTime(int hours, int minutes);

    void clearScreen();

    void update();

    // The whole display as canvas, the prompt area included, for graphics; restoreLayout goes back to the usual
    // canvas, frame and prompt area
    void clearFullScreen();
    void updateFullScreen();
    void restoreLayout();

private:
    void drawFrame();

public:

private:
};

// Returned by KeyboardInput::getInputAsAngle when the input does not parse
constexpr double ANGLE_INVALID = -100000;

class KeyboardInput {
public:
    char buffer[50] = {};
    uint8_t length = 0;

    void update();

    void clearPrompt();

    void setListener(KeyboardListener *kl);

    void setRootListener(KeyboardListener *rl);

    void prompt();

    int getInputAsInt();

    double getInputAsAngle();

    double getInputAsDouble();

    bool getInputAs3Ints(uint32_t *i1, uint32_t *i2, uint32_t *i3);

    void lockCaps();

    void unlockCaps();

private:
    KeyboardListener *root = nullptr;
    KeyboardListener *listener = nullptr;
    boolean capsLocked = false;
};


class LatitudeInput : public KeyboardListener {
public:
    LatitudeInput()
        : KeyboardListener("") { }

    void setParent(KeyboardListener *p) override;

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

    double latitude = 0;
    boolean set = false;
};

class LongitudeInput : public KeyboardListener {
public:
    LongitudeInput() : KeyboardListener("") { }

    void setParent(KeyboardListener *p) override;

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

    double longitude = 0;
    boolean set = false;
};


class TimeInput : public KeyboardListener {
public:
    TimeInput() : KeyboardListener("") { }

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

    uint32_t hours = 0;
    uint32_t minutes = 0;
    uint32_t seconds = 0;
    boolean set = false;
};

class DateInput : public KeyboardListener {
public:
    DateInput() : KeyboardListener("") { }

    void display() override;

    bool notifyCharacter(char c) override;

    void notifyEsc() override;

    void notifyTab() override;

    void notifyDel() override;

    void notifyEnter() override;

    uint32_t year = 0;
    uint32_t month = 0;
    uint32_t day = 0;
    boolean set = false;
};


// Wizards: a sequence of inputs, done() acts on them

class WizardBase : public KeyboardListener {
public:
    explicit WizardBase(const char *n)
        : KeyboardListener(n) {
    }

    void display() override = 0;
    bool notifyCharacter(char c) override;
    void notifyEsc() override;
    void notifyTab() override;
    void notifyDel() override;
    void notifyEnter() override;
};


class PointWizard : public WizardBase {

public:

    explicit PointWizard(const char *n);

    void display() override;
    void setParent(KeyboardListener *p) override;

protected:

    enum {
        LATITUDE,
        LONGITUDE,
        DONE
    } state;
    LatitudeInput *latIn;
    LongitudeInput *lonIn;

    virtual void done() = 0;
};


class ScalarWizard : public WizardBase {

public:
    explicit ScalarWizard(const char *n)
        : WizardBase(n) {
    }

    void display() override = 0;
    void setParent(KeyboardListener *p) override;
    bool notifyCharacter(char c) override;
    void notifyTab() override;
    void notifyDel() override;
    void notifyEnter() override;

protected:

    double input = 0;
    virtual void done() = 0;
};


extern Screen screen;
extern KeyboardInput keys;

#endif //NAVIPUTER_SCREEN_H