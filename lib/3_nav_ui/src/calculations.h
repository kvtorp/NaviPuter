//
// The screens of the navigation calculations: each runs its calculation from navigation.h, and shows the outcome
//

#ifndef NAVIPUTER_CALCULATIONS_H
#define NAVIPUTER_CALCULATIONS_H

#include <screen.h>
#include <navigation.h>


class LoxoDistanceCalculation : public CalculationBase {
public:
    LoxoDistanceCalculation() : CalculationBase("Distance Ori/Dest") { }

protected:
    void enter() override;
};


class LoxoDestinationCalculation : public CalculationBase {
public:
    LoxoDestinationCalculation() : CalculationBase("Destin. Ori/Crs") { }

protected:
    void enter() override;
};


// The course offset, a guided calculation: asks for what is missing, then calculates

// The calculation for the offset the wizard holds
class CourseOffsetCalculation : public CalculationBase {
public:
    explicit CourseOffsetCalculation(const course_offset_t *offset)
        : CalculationBase("Course offset"), offset(offset) { }

protected:
    void enter() override;

private:
    const course_offset_t *const offset;
};


// The distance to pass the destination by, into the offset the wizard holds
class OffsetDistanceWizard : public ScalarWizard {
public:
    explicit OffsetDistanceWizard(course_offset_t *offset) : ScalarWizard("Offset Distance"), offset(offset) { }

protected:
    void printQuestion() override;

    void formatValue(char *text, size_t size, double value) const override;

    void done() override;

private:
    course_offset_t *const offset;
};


// 1 passes by port, 0 by starboard, at the keyboard's left and right ends; into the offset the wizard holds
class OffsetDirectionWizard : public Page {
public:
    explicit OffsetDirectionWizard(course_offset_t *offset) : Page("Offset Course"), offset(offset) { }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;

private:
    course_offset_t *const offset;
};


/*
 * Asks for each value still missing: origin, destination, the distance to pass the destination by, and the side.
 * Then calculates. A step left without its value, by Esc or an entry that is not valid, abandons the calculation.
 * The distance and side are asked afresh each time, the origin and destination only if they are not set.
 */
class CourseOffsetCalculationWizard : public WizardBase {
public:
    // The wizards that set the origin and the destination, the ones of the menu
    CourseOffsetCalculationWizard(Page *originWizard, Page *destinationWizard)
        : WizardBase("Calculate Offset"), originWizard(originWizard), destinationWizard(destinationWizard) { }

    void resume() override;

protected:
    void enter() override;

private:
    enum step_t {
        NO_STEP,
        ORIGIN,
        DESTINATION,
        OFFSET_DISTANCE,
        OFFSET_DIRECTION,
        CALCULATION
    };

    // The step opened last
    step_t asked = NO_STEP;

    Page *const originWizard;
    Page *const destinationWizard;

    // Before the steps that are given it
    course_offset_t offset;

    OffsetDistanceWizard distanceWizard{&offset};
    OffsetDirectionWizard directionWizard{&offset};
    CourseOffsetCalculation calculation{&offset};

    step_t missingStep() const;

    void askNext();
};

#endif //NAVIPUTER_CALCULATIONS_H
