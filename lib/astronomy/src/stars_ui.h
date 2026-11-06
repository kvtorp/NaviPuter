//
// Created by kvtor on 01/11/2026.
//

#ifndef NAVIPUTER_STARS_UI_H
#define NAVIPUTER_STARS_UI_H

#include <screen.h>

class AlmanacTest : public CalculationBase {
public:
    explicit  AlmanacTest() : CalculationBase("Test almanac") {}

    void display() override;

private:

    void compute_body(uint8_t body);
};


class AlmanacBase : public CalculationBase {
public:
    AlmanacBase(uint8_t b);

    void display() override;

protected:

    uint8_t body;
    void compute_body();

    static const char* getBodyname(uint8_t b);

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



#endif //NAVIPUTER_STARS_UI_H
