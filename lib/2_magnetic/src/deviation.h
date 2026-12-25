//
// The deviation curve (info/magnetic.md, "Deviation as a curve"): the coefficients of Archibald Smith, fitted by least
// squares to the observations of the compass log in use,
//
//     Dev(θ) = A + B sin θ + C cos θ + D sin 2θ + E cos 2θ      θ the compass heading, east positive
//
// A the constant part, B and C the semicircular (permanent magnetism), D and E the quadrantal (induced). Derived, and
// never kept: made again from the log whenever it has changed.
//

#ifndef NAVIPUTER_DEVIATION_H
#define NAVIPUTER_DEVIATION_H
#include <basic_types.h>

constexpr uint8_t DEVIATION_MOST_TERMS = 5;

typedef struct deviation_curve_t {
    uint8_t terms = 0;              // 0 for no curve, else 1 (A), 3 (A B C) or 5
    double coefficients[DEVIATION_MOST_TERMS] = {};     // A B C D E, degrees; those not fitted 0
    uint32_t observations = 0;      // in use, that it is fitted to
    double rms = 0;                 // degrees, the root mean square of the residuals, as a navigator reads it
    double largest = 0;             // degrees, the largest residual
    bool checked = false;           // more observations than terms: the residuals say something
} deviation_curve_t;

/*
 * Accumulates the observations of a fit, compass heading and deviation in degrees, two passes over them: first the
 * sums, then, with the curve solved, the residuals
 */
class DeviationFit {
public:
    void add(double compass, double deviation);

    // The curve from the observations added: as many terms as their count allows, 5 from five, 3 from three, 1 from
    // one, fewer where their headings do not tell the terms apart. False for none
    bool solve(deviation_curve_t *curve);

    // The second pass: each observation's residual against the curve solved
    void residual(const deviation_curve_t &curve, double compass, double deviation);
    void finish(deviation_curve_t *curve) const;

private:
    double normal[DEVIATION_MOST_TERMS][DEVIATION_MOST_TERMS] = {};
    double right[DEVIATION_MOST_TERMS] = {};
    uint32_t count = 0;
    double squares = 0;
    double largest = 0;
};

// The deviation the curve gives at a compass heading, degrees, east positive
double curve_deviation(const deviation_curve_t &curve, double compass);

// The compass heading of a magnetic one: C = M - Dev(C), by iteration
double compass_from_magnetic(const deviation_curve_t &curve, double magnetic);

// The curve of the compass log in use, made again only when the log has changed. False when it has none: no
// observation in use, or the log cannot be read
bool deviation_curve(deviation_curve_t *curve);

#endif //NAVIPUTER_DEVIATION_H
