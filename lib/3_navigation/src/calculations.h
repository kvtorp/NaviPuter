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

class DisplayOrigin : public CalculationBase {
public:
    explicit DisplayOrigin()
        : CalculationBase("Display Origin") {
    }

    void display() override;
};

class ClearOrigin : public CalculationBase {
public:
    explicit ClearOrigin()
        : CalculationBase("Clear Origin") {
    }

    void display() override;
};


class DisplayDestination : public CalculationBase {
public:
    explicit DisplayDestination()
        : CalculationBase("Display Destination") {
    }

    void display() override;
};

class ClearDestination : public CalculationBase {
public:
    explicit ClearDestination()
        : CalculationBase("Clear Destination") {
    }

    void display() override;
};

class DisplayCourse : public CalculationBase {
public:
    explicit DisplayCourse()
        : CalculationBase("Display Destination") {
    }

    void display() override;
};

class ClearCourse : public CalculationBase {
public:
    explicit ClearCourse()
        : CalculationBase("Clear Destination") {
    }

    void display() override;
};

class DisplayDistance : public CalculationBase {
public:
    explicit DisplayDistance()
        : CalculationBase("Display Destination") {
    }

    void display() override;
};

class ClearDistance : public CalculationBase {
public:
    explicit ClearDistance()
        : CalculationBase("Clear Destination") {
    }

    void display() override;
};
#endif //NAVIPUTER_CALCULATIONS_H