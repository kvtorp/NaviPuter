//
// Created by kvtor on 28/11/2026.
//

#ifndef NAVIPUTER_STARS_FIX_H
#define NAVIPUTER_STARS_FIX_H

#include "stars_base.h"

/*
 * Most sights a fix can be calculated from. The working memory is allocated on the heap for the calculation only,
 * and is worst case: 1256 bytes per sight, 32 bytes per intercept, both of every pair, and 8 bytes per pool
 * intercept for the distances. At 50 sights: 63 kB + 78 kB + 20 kB = 161 kB.
 */
constexpr uint32_t FIX_MAX_SIGHTS = 50;

// nm. The smallest radius around the most central intercept that is averaged, and the bold circle of the plot
constexpr double FINE_FLOOR_RADIUS = 10.0;

typedef struct fix_result_t {
    enum { NO_FIX, CONVERGED, DIVERGED } outcome = NO_FIX;
    // Of a converged fix only. CONSISTENT and HEAVY_TAIL compare CEP75 / CEP50 with the shape ratio threshold
    enum { NOT_JUDGED, TOO_FEW_TO_JUDGE, CONSISTENT, HEAVY_TAIL } shape = NOT_JUDGED;
    bool legendary = false;         // Consistent, tight, and from enough sights: a job done thoroughly and well
    uint32_t sightCount = 0;        // Complete observations taken into the calculation
    uint32_t inaccurateCount = 0;   // Of those, the ones in no pool intercept, now marked INACCURATE
    uint32_t suspectCount = 0;      // Of those, the ones in no averaged intercept, now marked SUSPECT
    uint32_t usedCount = 0;         // Of those, the ones neither inaccurate nor suspect
    uint32_t interceptCount = 0;    // Intercepts of all accepted pairs, both of each pair
    uint32_t poolCount = 0;         // Intercepts within the coarse radius of the densest one, one of each pair
    uint32_t selectedCount = 0;     // Pool intercepts averaged into the final estimate
    uint32_t iterations = 0;
    // nm, nearest rank over all pool intercepts, from the final position. The scatter of the intercepts, not the
    // uncertainty of the position; never to be divided by the square root of the count, the intercepts are correlated
    double cep50 = 0;
    double cep75 = 0;
    double shapeRatio = 0;          // CEP75 / CEP50; 0 if CEP50 is 0
    double shapeRatioThreshold = 0; // The setting the shape was judged with
    position_coords position;       // Geodetic, degrees
    Vector3D location = {};         // Earth-fixed geocentric unit vector; zero without a fix
    bool logged = false;            // Written to the result log
} fix_result_t;

/*
 * Calculates a fix from the observation list, see info/fix-scoring.md. Run by Calculate.
 * shapeRatioThreshold: CEP75 / CEP50 above which the fix has a heavy tail, a setting.
 *
 * Return value: false if the calculation could not be done: too many sights (sightCount then exceeds
 * FIX_MAX_SIGHTS), not enough memory, or a file or reduction error; position is then not set. True with outcome
 * NO_FIX if there were no intercepts to work with.
 */
bool calculate_fix(double shapeRatioThreshold, fix_result_t *result);

#endif //NAVIPUTER_STARS_FIX_H
