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

    void display() override;
};


class LoxoDestinationCalculation : public LoxoCalculationBase {
public:
    explicit LoxoDestinationCalculation()
        : LoxoCalculationBase("Destin. Ori/Crs") {
    }

    void display() override;
};


class CourseOffsetCalculation : public LoxoCalculationBase {
public:
    explicit CourseOffsetCalculation()
        : LoxoCalculationBase("Course offset") {
    }

    void display() override;
};


// The course offset, a guided calculation: asks for what is missing, then calculates

class OffsetDistanceWizard : public ScalarWizard {
public:
    explicit OffsetDistanceWizard()
        : ScalarWizard("Offset Distance") {
    }

    void display() override;

protected:
    void done() override;
};


class OffsetDirectionWizard : public KeyboardListener {
public:
    explicit OffsetDirectionWizard()
        : KeyboardListener("Offset Course") {
    }

    void display() override;
    bool notifyCharacter(char c) override;
    void notifyEsc() override;
    void notifyTab() override;
    void notifyDel() override;
    void notifyEnter() override;
};


class CourseOffsetCalculationWizard : public WizardBase {

public:

    CourseOffsetCalculationWizard();

    void display() override;
};

#endif //NAVIPUTER_CALCULATIONS_H
