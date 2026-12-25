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
 * nm. The longest run from the earliest sight to the latest of a running fix. The course and speed are known to a few
 * percent at best, so the run is too: at 20 nm, that is already as much as the error of a sight
 */
constexpr double FIX_MAX_RUN = 20.0;

/*
 * Calculates a fix from the observation list, see info/fix-scoring.md. Run by Calculate.
 * shapeRatioThreshold: CEP75 / CEP50 above which the fix has a heavy tail, a setting.
 * runCourse, runSpeed: the course sailed while the sights were taken, degrees true, and the speed, knots. A running
 * fix, for the time of the latest sight: each sight is moved on along the course by the run from its time. Speed 0
 * gives a stationary fix.
 *
 * Return value: false if the calculation could not be done: too many sights (sightCount then exceeds
 * FIX_MAX_SIGHTS), not enough memory, or a file or reduction error; position is then not set. True with outcome
 * NO_FIX if there were no intercepts to work with, and with RUN_TOO_LONG if the run from the earliest sight to the
 * latest is beyond FIX_MAX_RUN.
 */
bool calculate_fix(double shapeRatioThreshold, double runCourse, double runSpeed, fix_result_t *result);

/*
 * The emergency fix from two sights, the left and the right (info/fix-scoring.md, scenario 4): numbers in the
 * observation list, of the body on the navigator's left hand and the one on the right, facing between them. Of the
 * two points where their circles cross, the left-handed one is the observer's, so no pool is needed to tell them
 * apart; the other observations are left out, and keep their verdicts. As calculate_fix otherwise; NO_FIX if the pair
 * does not cut, the reason counted in the result
 */
bool calculate_two_sight_fix(uint32_t leftNumber, uint32_t rightNumber, double shapeRatioThreshold, double runCourse,
                             double runSpeed, fix_result_t *result);

#endif //NAVIPUTER_STARS_FIX_H
