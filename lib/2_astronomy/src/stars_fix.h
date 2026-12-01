//
// The fix from the observation list: intercepts, the pool, the iteration and its verdict
//

#ifndef NAVIPUTER_STARS_FIX_H
#define NAVIPUTER_STARS_FIX_H

#include <stars_types.h>

/*
 * Most sights a fix can be calculated from. The working memory is allocated on the heap for the calculation only,
 * and is worst case: 1256 bytes per sight, 32 bytes per intercept, both of every pair, and 8 bytes per pool
 * intercept for the distances. At 50 sights: 63 kB + 78 kB + 20 kB = 161 kB.
 */
constexpr uint32_t FIX_MAX_SIGHTS = 50;

// nm. The smallest radius around the most central intercept that is averaged, and the bold circle of the plot
constexpr double FINE_FLOOR_RADIUS = 10.0;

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
