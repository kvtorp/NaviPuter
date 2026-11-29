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

typedef struct fix_result_t {
    enum { NO_FIX, CONVERGED, DIVERGED } outcome = NO_FIX;
    uint32_t sightCount = 0;        // Complete observations taken into the calculation
    uint32_t inaccurateCount = 0;   // Of those, the ones in no pool intercept, now marked INACCURATE
    uint32_t suspectCount = 0;      // Of those, the ones in no averaged intercept, now marked SUSPECT
    uint32_t interceptCount = 0;    // Intercepts of all accepted pairs, both of each pair
    uint32_t poolCount = 0;         // Intercepts within the coarse radius of the densest one
    uint32_t selectedCount = 0;     // Pool intercepts averaged into the final estimate
    uint32_t iterations = 0;
    double medianDistance = 0;      // nm, median neighbour distance of the most central intercept, last iteration
    double quartileDistance = 0;    // nm, its 75th percentile neighbour distance
    position_coords position;       // Geodetic, degrees
} fix_result_t;

/*
 * Calculates a fix from the observation list, see info/fix-scoring.md. Run by Calculate.
 *
 * Return value: false if the calculation could not be done: too many sights (sightCount then exceeds
 * FIX_MAX_SIGHTS), not enough memory, or a file or reduction error; position is then not set. True with outcome
 * NO_FIX if there were no intercepts to work with.
 */
bool calculate_fix(fix_result_t *result);

#endif //NAVIPUTER_STARS_FIX_H
