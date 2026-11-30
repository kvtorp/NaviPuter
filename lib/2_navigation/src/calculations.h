#ifndef NAVIPUTER_CALCULATIONS_H
#define NAVIPUTER_CALCULATIONS_H

#include <screen.h>
#include <basic_types.h>


// The distance and side to pass the destination by, for the course offset calculation. Kept in memory only, not in
// the persistence record
typedef struct course_offset_t {
    scalar_p distance;  // nm
    int_p direction;    // 1 passes by starboard, -1 by port
} course_offset_t;

extern course_offset_t CourseOffset;


class LoxoCalculationBase : public CalculationBase {
public:
    explicit LoxoCalculationBase(const char * n) : CalculationBase(n) { }

protected:
    void calculateLoxoCourseDist(bool verbose);

    void calculateLoxoDest(bool verbose);

    void calculateCourseOffset(bool verbose);
};


class LoxoDistanceCalculation : public LoxoCalculationBase {
public:
    explicit LoxoDistanceCalculation() : LoxoCalculationBase("Distance Ori/Dest") { }

protected:
    void enter() override;
};


class LoxoDestinationCalculation : public LoxoCalculationBase {
public:
    explicit LoxoDestinationCalculation()
        : LoxoCalculationBase("Destin. Ori/Crs") {
    }

protected:
    void enter() override;
};


class CourseOffsetCalculation : public LoxoCalculationBase {
public:
    explicit CourseOffsetCalculation()
        : LoxoCalculationBase("Course offset") {
    }

protected:
    void enter() override;
};


// The course offset, a guided calculation: asks for what is missing, then calculates

class OffsetDistanceWizard : public ScalarWizard {
public:
    explicit OffsetDistanceWizard()
        : ScalarWizard("Offset Distance") {
    }

protected:
    void printQuestion() override;

    void done() override;
};


// 0 passes by starboard, 1 by port
class OffsetDirectionWizard : public Page {
public:
    explicit OffsetDirectionWizard()
        : Page("Offset Course") {
    }

    bool notifyCharacter(char c) override;

protected:
    void enter() override;
};


/*
 * Asks for each value still missing: origin, destination, the distance to pass the destination by, and the side.
 * Then calculates. A step left without its value, by Esc or an entry that is not valid, abandons the calculation.
 * The distance and side are asked afresh each time, the origin and destination only if they are not set.
 */
class CourseOffsetCalculationWizard : public WizardBase {
public:
    CourseOffsetCalculationWizard();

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

    // The point wizards of navigation_values.h, which this header cannot include: allocated once, in the constructor
    Page *const originWizard;
    Page *const destinationWizard;

    OffsetDistanceWizard distanceWizard;
    OffsetDirectionWizard directionWizard;
    CourseOffsetCalculation calculation;

    step_t missingStep() const;

    void askNext();
};

#endif //NAVIPUTER_CALCULATIONS_H
