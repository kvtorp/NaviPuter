#include "deviation.h"
#include "compass_log.h"
#include <logging.h>
#include <Arduino.h>
#include <math.h>
#include <string.h>

// A pivot below this part of the observations' count: the headings do not tell that term from the others
static constexpr double SINGULAR = 1e-6;

// The iterations of compass from magnetic: each shrinks the error by the curve's slope, well under 1
static constexpr int ITERATIONS = 12;

static void basis(const double compass, double *row) {
    const double theta = compass * DEG_TO_RAD;
    row[0] = 1;
    row[1] = sin(theta);
    row[2] = cos(theta);
    row[3] = sin(2 * theta);
    row[4] = cos(2 * theta);
}

void DeviationFit::add(const double compass, const double deviation) {
    double row[DEVIATION_MOST_TERMS];
    basis(compass, row);

    for (int i = 0; i < DEVIATION_MOST_TERMS; i++) {
        for (int j = 0; j < DEVIATION_MOST_TERMS; j++) {
            normal[i][j] += row[i] * row[j];
        }

        right[i] += row[i] * deviation;
    }

    count++;
}

// The normal equations of the first terms solved by elimination with partial pivoting; false where a pivot is too small
static bool solve_terms(const double normal[DEVIATION_MOST_TERMS][DEVIATION_MOST_TERMS],
                        const double right[DEVIATION_MOST_TERMS], const int terms, const uint32_t count,
                        double *solution) {
    double a[DEVIATION_MOST_TERMS][DEVIATION_MOST_TERMS + 1];

    for (int i = 0; i < terms; i++) {
        for (int j = 0; j < terms; j++) {
            a[i][j] = normal[i][j];
        }

        a[i][terms] = right[i];
    }

    for (int column = 0; column < terms; column++) {
        int pivot = column;

        for (int row = column + 1; row < terms; row++) {
            pivot = fabs(a[row][column]) > fabs(a[pivot][column]) ? row : pivot;
        }

        if (fabs(a[pivot][column]) < SINGULAR * count) {
            return false;
        }

        for (int j = 0; j <= terms; j++) {
            const double held = a[column][j];
            a[column][j] = a[pivot][j];
            a[pivot][j] = held;
        }

        for (int row = 0; row < terms; row++) {
            if (row == column) {
                continue;
            }

            const double factor = a[row][column] / a[column][column];

            for (int j = column; j <= terms; j++) {
                a[row][j] -= factor * a[column][j];
            }
        }
    }

    for (int i = 0; i < terms; i++) {
        solution[i] = a[i][terms] / a[i][i];
    }

    return true;
}

bool DeviationFit::solve(deviation_curve_t *curve) {
    *curve = deviation_curve_t();
    curve->observations = count;

    // As many terms as the observations allow, fewer where the headings cannot tell them apart
    const int allowed = count >= 5 ? 5 : count >= 3 ? 3 : count >= 1 ? 1 : 0;

    for (int terms = allowed; terms > 0; terms -= 2) {
        double solution[DEVIATION_MOST_TERMS] = {};
        const bool solved = solve_terms(normal, right, terms, count, solution);

        if (solved) {
            curve->terms = (uint8_t) terms;
            memcpy(curve->coefficients, solution, sizeof(solution));
            return true;
        }
    }

    return false;
}

void DeviationFit::residual(const deviation_curve_t &curve, const double compass, const double deviation) {
    const double off = deviation - curve_deviation(curve, compass);
    squares += off * off;
    largest = fmax(largest, fabs(off));
}

void DeviationFit::finish(deviation_curve_t *curve) const {
    curve->checked = curve->observations > curve->terms;
    curve->rms = curve->observations > 0 ? sqrt(squares / (double) curve->observations) : 0;
    curve->largest = largest;
}

double curve_deviation(const deviation_curve_t &curve, const double compass) {
    double row[DEVIATION_MOST_TERMS];
    double deviation = 0;
    basis(compass, row);

    for (int i = 0; i < curve.terms; i++) {
        deviation += curve.coefficients[i] * row[i];
    }

    return deviation;
}

double compass_from_magnetic(const deviation_curve_t &curve, const double magnetic) {
    double compass = magnetic;

    for (int n = 0; n < ITERATIONS; n++) {
        compass = magnetic - curve_deviation(curve, compass);
    }

    return fmod(fmod(compass, 360) + 360, 360);
}

// The curve of the log as it was last read, and the count of changes then
static deviation_curve_t cached;
static bool cachedFound = false;
static uint32_t cachedChanges = UINT32_MAX;
static const char *cachedPath = nullptr;        // The navigator's log or the self test's

static bool wrap_fit(DeviationFit &fit, deviation_curve_t *curve) {
    compass_observation_t observation;

    for (uint32_t slot = 0; slot < compassLog.count(); slot++) {
        const bool read = compassLog.get(slot, &observation);

        if (read && observation.used) {
            fit.add(observation.compass, observation_deviation(observation));
        }
    }

    const bool solved = fit.solve(curve);

    for (uint32_t slot = 0; solved && slot < compassLog.count(); slot++) {
        const bool read = compassLog.get(slot, &observation);

        if (read && observation.used) {
            fit.residual(*curve, observation.compass, observation_deviation(observation));
        }
    }

    if (solved) {
        fit.finish(curve);
    }

    return solved;
}

bool deviation_curve(deviation_curve_t *curve) {
    if (cachedChanges == compass_log_changes() && cachedPath == compassLog.path()) {
        *curve = cached;
        return cachedFound;
    }

    DeviationFit fit;
    const bool opened = compassLog.begin();
    const bool found = opened && wrap_fit(fit, &cached);
    compassLog.end();

    cachedFound = found;
    cachedChanges = compass_log_changes();
    cachedPath = compassLog.path();

    if (!found) {
        cached = deviation_curve_t();
    } else {
        LOG_STATUS("Deviation curve: %u terms from %lu observations, rms %.2f, largest %.2f", (unsigned) cached.terms,
                   (unsigned long) cached.observations, cached.rms, cached.largest);
    }

    *curve = cached;
    return found;
}
