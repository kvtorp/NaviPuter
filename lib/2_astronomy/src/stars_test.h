//
// Tests and diagnostics of the astronomy: the almanac, and the files on the card. Test code lives with what
// it tests, see info/layering.md
//

#ifndef NAVIPUTER_STARS_TEST_H
#define NAVIPUTER_STARS_TEST_H

#include <screen.h>


class AlmanacTest : public CalculationBase {
public:
    explicit  AlmanacTest() : CalculationBase("Test almanac") {}

protected:
    void enter() override;

private:

    void compute_body(uint8_t body);
};


class CheckStarFiles : public CalculationBase {
public:
    explicit CheckStarFiles()
        : CalculationBase("Check star files") {
    }

protected:
    void enter() override;
};

#endif //NAVIPUTER_STARS_TEST_H
