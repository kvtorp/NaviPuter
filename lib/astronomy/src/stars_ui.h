//
// Created by kvtor on 01/11/2026.
//

#ifndef NAVIPUTER_STARS_UI_H
#define NAVIPUTER_STARS_UI_H

#include <screen.h>
#include <index.h>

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

private:

    lookup_seq input;
    index_result_t found;

    void draw();

};


extern AlmanacBase almanac;

#endif //NAVIPUTER_STARS_UI_H
