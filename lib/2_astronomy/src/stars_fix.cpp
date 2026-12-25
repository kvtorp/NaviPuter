#include "stars_fix.h"
#include <Arduino.h>
#include "stars_calc.h"
#include "ephemeris_files.h"
#include "observation_files.h"
#include "result_log.h"
#include <vector.h>
#include <geodesy.h>
#include <angles.h>
#include <logging.h>
#include <esp_heap_caps.h>
#include <algorithm>
#include <cstdlib>
#include <new>

/*
 * Fix calculation, from the observation list to a position, see info/fix-scoring.md:
 * 0. Every pair of complete observations that is in general position gives two intercepts. Each is stored as the
 * left-handed intercept of its pair as listed: the right-handed one is stored with the observations swapped
 * 1. The intercept with the most others within the coarse radius, and those others, are the pool. Observations in
 * no pool intercept are marked INACCURATE. The normalised mean of the pool is the first estimate
 * 2. Iterate: reduce the contributing observations again at the estimate, recompute the pool intercepts, find the
 * pool intercept with the smallest median distance to the others, and average the pool intercepts within that
 * distance, or within the fine floor radius if larger. Stop when the estimate no longer moves, or moves more than
 * in the previous iteration. Observations in no intercept averaged in the last iteration are marked SUSPECT; their
 * intercepts stay in the pool, so the spread of the fix shows them
 *
 * A running fix: before step 0, each sight gets its run from its own time to the latest sight, the time of the fix.
 * Each reduction is then made where the observer was at the sight, and step 8 of the reduction moves the circle of
 * position on to the fix. The stored reductions of the step 0 intercepts were made elsewhere, so their circles are
 * moved from there: off by up to the run, well within the coarse radius, and the iteration puts that right.
 *
 * Everything runs in memory. The working memory is allocated for the calculation and freed after it, in three
 * blocks: the observations, the intercepts and the distances.
 * The observation list is written back at the end, with the reductions at the final estimate and the verdicts.
 * The intercept list holds the step 0 intercepts, the pool in use. The fix list holds every estimate.
 */

static constexpr double COARSE_RADIUS = 1000.0; // nm
static constexpr double CONVERGENCE_TOLERANCE = 0.01; // nm
// A movement larger than the one before, but below this, is the precision of the sights reached: a fix. Above it,
// the observations are badly conditioned
static constexpr double SETTLED_MOVEMENT = 2.0; // nm
static constexpr uint32_t MAX_ITERATIONS = 10;

// Step 3. Below this many pool intercepts (about 6 sights) the shape of the scatter is chance
static constexpr uint32_t MIN_POINTS_FOR_SHAPE = 15;
// A guess, to be revised once careful sights show what can be achieved
static constexpr double LEGENDARY_RADIUS = 10.0; // nm
static constexpr uint32_t LEGENDARY_MIN_SIGHTS = 6;

/*
 * The Moon against the stars. The watch fast or slow, the stars agree as well as ever, on a position wrong in
 * longitude; only the Moon, moving among them by half a degree an hour, shows it. A bad Moon sight looks the same, so
 * the navigator is asked, never corrected.
 *
 * Off: by more than the floor, and than so many times what the scatter of the stars makes the Moon uncertain by. Moon
 * sights that agree with each other, as ones that start and end a round do, are taken together: the more there are,
 * the less they need to be off
 */
static constexpr uint32_t MOON_MIN_STARS = 4;
static constexpr double MOON_OFF_FLOOR = 5.0; // nm. A watch some 10 to 15 minutes off, with the Moon well placed
static constexpr double MOON_OFF_LEAST_FLOOR = 2.5; // nm, however many agree: an error they share, such as of the limb, stays
static constexpr double MOON_OFF_SCATTER = 3.0;
static constexpr double MOON_AGREE = 0.5; // The spread of Moon sights that agree, at most this share of their mean
// Of the stars' azimuths: the normal equations' determinant over the square of the count, 1/4 when spread all round
static constexpr double MOON_MIN_SPREAD = 0.02;

// A CEP50 below this is all intercepts in one point, only seen with synthetic sights
static constexpr double ZERO_CEP = 1e-6; // nm

// Experiment: run all MAX_ITERATIONS, logging where the stop rules apply; false makes the first one stop
static constexpr bool RUN_ALL_ITERATIONS = false;

// A complete observation in memory, with its number in the observation list
typedef struct sight_t {
    uint32_t number = 0;
    observation_t observation;
} sight_t;

// The left-handed intercept of sights left and right, indices into the sights, in this order
typedef struct intercept_t {
    uint16_t left;
    uint16_t right;
    uint16_t number;    // In the intercept list
    bool active;        // In the pool
    bool selected;      // Averaged into the estimate, last iteration
    Vector3D location;  // Earth-fixed geocentric
} intercept_t;

// Working memory, for the calculation only
static sight_t *sights = nullptr;
static uint32_t sightCount = 0;
static intercept_t *intercepts = nullptr;
static uint32_t interceptCount = 0;
static double *distances = nullptr;

// For counting the observations before there is memory to load them into
static observation_t countingObservation;

// An emergency fix from two sights, the left and the right, numbers in the observation list; otherwise all in scope
typedef struct fix_hand_t {
    bool given = false;
    uint32_t left = 0;
    uint32_t right = 0;
} fix_hand_t;

static fix_hand_t hand;


static double square(const double value) {
    return value * value;
}

/*
 * Distances between intercepts are compared as squared chords on the unit sphere: they rank as the distance, and
 * need no square root. At the distances that matter, chord and arc are the same, so radii are converted as arcs.
 */
static double radius_squared(const double nm) {
    return square(nm * RADIANS_PER_NM);
}

static double distance_squared(const Vector3D &a, const Vector3D &b) {
    const Vector3D difference = a - b;
    return dot(difference, difference);
}

static double squared_to_nm(const double distanceSquared) {
    return sqrt(distanceSquared) / RADIANS_PER_NM;
}

// The great circle distance of a squared chord, for figures shown to the navigator: half the chord is the sine of
// half the angle
static double squared_to_arc_nm(const double distanceSquared) {
    const double half_chord = sqrt(distanceSquared) / 2;
    return 2 * atan2(half_chord, sqrt(std::max(0.0, 1 - square(half_chord)))) / RADIANS_PER_NM;
}

static void *allocate(const size_t bytes, const char *what) {
    void *memory = malloc(bytes);

    if (memory == nullptr) {
        LOG_ERROR("ER0443", "Could not allocate %lu bytes for %s, largest free block %lu bytes",
                  (unsigned long) bytes, what, (unsigned long) heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        return nullptr;
    }

    LOG_STATUS("Allocated %lu bytes for %s", (unsigned long) bytes, what);
    return memory;
}

static void free_working_memory() {
    free(distances);
    free(intercepts);
    free(sights);

    distances = nullptr;
    intercepts = nullptr;
    sights = nullptr;
    sightCount = 0;
    interceptCount = 0;
}


/*
 * Loading and saving the observations
 */

static bool is_reduced(const observation_t &observation) {
    return observation.state == observation_t::COMPLETE || observation.state == observation_t::INACCURATE ||
           observation.state == observation_t::SUSPECT;
}

// Of a two-sight fix, its two sights only
static bool is_in_scope(const observation_t &observation, const uint32_t number) {
    return is_reduced(observation) && (!hand.given || number == hand.left || number == hand.right);
}

static bool wrap_load_sights(fix_result_t *result) {
    const uint32_t observationCount = observationList.getObservationCount();

    for (uint32_t number = 0; number < observationCount; number++) {
        const bool fetched = observationList.getObservation(number, &countingObservation);

        if (!fetched) {
            LOG_ERROR("ER0445", "Observation %lu could not be read for counting", (unsigned long) number);
            return false;
        }

        result->sightCount += is_in_scope(countingObservation, number) ? 1 : 0;
    }

    if (result->sightCount > FIX_MAX_SIGHTS) {
        LOG_ERROR("ER0444", "%lu sights, at most %lu can be used for a fix", (unsigned long) result->sightCount,
                  (unsigned long) FIX_MAX_SIGHTS);
        return false;
    }

    if (result->sightCount == 0) {
        return true;
    }

    sights = static_cast<sight_t *>(allocate(result->sightCount * sizeof(sight_t), "observations"));

    if (sights == nullptr) {
        return false;
    }

    // Read through the counting buffer, as only the observations in scope have room
    for (uint32_t number = 0; number < observationCount && sightCount < result->sightCount; number++) {
        const bool fetched = observationList.getObservation(number, &countingObservation);

        if (!fetched) {
            LOG_ERROR("ER0446", "Observation %lu could not be read", (unsigned long) number);
            return false;
        }

        if (!is_in_scope(countingObservation, number)) {
            continue;
        }

        sight_t *sight = new (&sights[sightCount]) sight_t();
        sight->number = number;
        sight->observation = countingObservation;

        // The verdict is made again on every calculation
        sight->observation.state = observation_t::COMPLETE;
        sightCount++;
    }

    return true;
}

// Loads the complete, inaccurate and suspect observations, all as complete
static bool load_sights(fix_result_t *result) {
    observationList.begin();
    const bool loaded = wrap_load_sights(result);
    observationList.end();

    return loaded;
}

static bool wrap_save_sights() {
    for (uint32_t i = 0; i < sightCount; i++) {
        const bool stored = observationList.setObservation(sights[i].number, &sights[i].observation);

        if (!stored) {
            LOG_ERROR("ER0447", "Observation %lu could not be saved", (unsigned long) sights[i].number);
            return false;
        }
    }

    return true;
}

static bool save_sights() {
    observationList.begin();
    const bool saved = wrap_save_sights();
    observationList.end();

    return saved;
}


/*
 * The runs of a running fix
 */

// Hours from one time to another, by their Julian dates; the day and its fraction apart, to keep the precision
static double hours_between(const timepoint_t &from, const timepoint_t &to) {
    return (((double) to.julianDay - (double) from.julianDay) + (to.julianDateFraction - from.julianDateFraction)) * 24;
}

// The time of a sight, with its Julian date, as the almanac has it
static const timepoint_t &sight_time(const uint32_t s) {
    return sights[s].observation.step1.almanac.step0.timepoint;
}

/*
 * The time of the fix, the latest sight, and the run from the earliest sight to it. Each sight gets its run to the
 * fix: the course, and the speed times its time before the fix. Sights need not have been entered in order.
 */
static void set_runs(fix_result_t *result) {
    uint32_t earliest = 0;
    uint32_t latest = 0;

    for (uint32_t s = 1; s < sightCount; s++) {
        earliest = hours_between(sight_time(s), sight_time(earliest)) > 0 ? s : earliest;
        latest = hours_between(sight_time(latest), sight_time(s)) > 0 ? s : latest;
    }

    result->fixTime = sight_time(latest);
    result->runDistance = result->runSpeed * hours_between(sight_time(earliest), sight_time(latest));

    for (uint32_t s = 0; s < sightCount; s++) {
        observation_t *observation = &sights[s].observation;
        observation->step0.runCourse = deg2rad(result->runCourse);
        observation->step0.runDistance = result->runSpeed * hours_between(sight_time(s), result->fixTime);
    }

    LOG_STATUS("Fix for %02lu:%02lu:%02lu, course %.1f, speed %.1f kn, run %.2f nm from the earliest sight",
               (unsigned long) result->fixTime.hour, (unsigned long) result->fixTime.minute,
               (unsigned long) result->fixTime.second, result->runCourse, result->runSpeed, result->runDistance);
}

// Moves the circle of each sight on by its run, from where it was last reduced, for the step 0 intercepts
static bool advance_sights() {
    for (uint32_t s = 0; s < sightCount; s++) {
        observation_t *observation = &sights[s].observation;
        observation->state = observation_t::ZENITH_ANGLE_KNOWN;
        step8_advance_to_fix(observation);

        if (observation->state != observation_t::COMPLETE) {
            LOG_ERROR("ER0466", "Observation %lu could not be moved on to the fix",
                      (unsigned long) (sights[s].number + 1));
            return false;
        }
    }

    return true;
}


/*
 * Step 0: intercepts of every pair in general position
 */

static void log_intercept(const intercept_t &intercept) {
    const Vector3D &location = intercept.location;
    const double horizontal = sqrt(location.x * location.x + location.y * location.y);
    const double geocentric_latitude = atan2(location.z, horizontal);
    const position_coords geodetic = position_at_location(location);

    LOG_STATUS("Intercept %u, observations %lu and %lu: latitude %.6f geodetic, %.6f geocentric, longitude %.6f",
               (unsigned) intercept.number, (unsigned long) (sights[intercept.left].number + 1),
               (unsigned long) (sights[intercept.right].number + 1), geodetic.latitude, rad2deg(geocentric_latitude),
               geodetic.longitude);
}

static void add_intercept(const uint32_t left, const uint32_t right, const Vector3D &location) {
    intercept_t *intercept = &intercepts[interceptCount];

    intercept->left = left;
    intercept->right = right;
    intercept->number = interceptCount;
    intercept->active = true;
    intercept->selected = false;
    intercept->location = location;

    log_intercept(*intercept);
    interceptCount++;
}

// Not an error: the pair is too close, crosses badly, or is otherwise badly conditioned. Gives the check that
// rejected it, with the value it was made on
static void log_rejection(const uint32_t left, const uint32_t right, const pair_check_t &check) {
    // As the observation list shows them, from 1
    const unsigned long leftNumber = sights[left].number + 1;
    const unsigned long rightNumber = sights[right].number + 1;

    switch (check.outcome) {
        case pair_check_t::TOO_CLOSE:
            LOG_STATUS("Observations %lu and %lu rejected, bodies %.1f degrees apart", leftNumber, rightNumber,
                       rad2deg(check.separationAngle));
            break;
        case pair_check_t::BARELY_CROSSING:
            LOG_STATUS("Observations %lu and %lu rejected, circles %s, z squared %.4f", leftNumber, rightNumber,
                       check.zSquared > 0 ? "barely cross" : "do not cross", check.zSquared);
            break;
        case pair_check_t::CROSSING_BADLY:
            LOG_STATUS("Observations %lu and %lu rejected, lines of position cross at %.1f degrees", leftNumber,
                       rightNumber, rad2deg(check.azimuthDifference));
            break;
        default:
            LOG_STATUS("Observations %lu and %lu rejected, not reduced", leftNumber, rightNumber);
            break;
    }
}

// Counted by why, for a NO_FIX to say
static void count_rejection(const pair_check_t &check, fix_result_t *result) {
    result->pairsTooClose += check.outcome == pair_check_t::TOO_CLOSE ? 1 : 0;
    result->pairsTouching += check.outcome == pair_check_t::BARELY_CROSSING ? 1 : 0;
    result->pairsCuttingBadly += check.outcome == pair_check_t::CROSSING_BADLY ? 1 : 0;
}

// The index among the sights of an observation's number; sightCount if not loaded
static uint32_t sight_index(const uint32_t number) {
    uint32_t index = 0;

    while (index < sightCount && sights[index].number != number) {
        index++;
    }

    return index;
}

// The emergency fix: the left-handed intercept of the pair as the navigator gave it, the observer's, alone
static void compute_handed_intercept(fix_result_t *result) {
    const uint32_t left = sight_index(hand.left);
    const uint32_t right = sight_index(hand.right);

    if (left >= sightCount || right >= sightCount || left == right) {
        LOG_STATUS("Two-sight fix: observations %lu and %lu are not two reduced sights",
                   (unsigned long) (hand.left + 1), (unsigned long) (hand.right + 1));
        return;
    }

    Vector3D intercept;
    Vector3D inverseIntercept;
    pair_check_t check;

    const bool accepted = compute_intercepts(&sights[left].observation, &sights[right].observation, &intercept,
                                             &inverseIntercept, &check, true);

    if (!accepted) {
        log_rejection(left, right, check);
        count_rejection(check, result);
        return;
    }

    LOG_STATUS("Two-sight fix: observation %lu on the left, %lu on the right", (unsigned long) (hand.left + 1),
               (unsigned long) (hand.right + 1));
    add_intercept(left, right, intercept);
}

static void compute_all_intercepts(fix_result_t *result) {
    if (hand.given) {
        compute_handed_intercept(result);
        return;
    }

    for (uint32_t left = 0; left < sightCount; left++) {
        for (uint32_t right = left + 1; right < sightCount; right++) {
            Vector3D intercept;
            Vector3D inverseIntercept;
            pair_check_t check;

            const bool accepted = compute_intercepts(&sights[left].observation, &sights[right].observation,
                                                     &intercept, &inverseIntercept, &check);

            if (!accepted) {
                log_rejection(left, right, check);
                count_rejection(check, result);
                continue;
            }

            // The inverse intercept is the left-handed intercept of the pair the other way round
            add_intercept(left, right, intercept);
            add_intercept(right, left, inverseIntercept);
        }
    }
}


/*
 * Step 1: the pool, the first estimate, and the verdicts
 */

/*
 * The two intercepts of a pair are added one after the other, so before the pool is compacted they are 2k and 2k + 1.
 * Two sights give one position, so pairs are counted rather than intercepts: a pair is near if either of its
 * intercepts is. Otherwise the far intercept of a pair could add a neighbour to a candidate at the edge of the
 * cluster, and draw the pool towards it.
 */
static void count_near_pairs(const Vector3D &centre, const double coarseSquared, const double fineSquared,
                             uint32_t *coarse, uint32_t *fine) {
    *coarse = 0;
    *fine = 0;

    for (uint32_t i = 0; i + 1 < interceptCount; i += 2) {
        const double nearer = std::min(distance_squared(intercepts[i].location, centre),
                                       distance_squared(intercepts[i + 1].location, centre));
        *coarse += nearer <= coarseSquared ? 1 : 0;
        *fine += nearer <= fineSquared ? 1 : 0;
    }
}

/*
 * The intercept with the most pairs within the coarse radius. Of equals, the one with the most within the fine floor
 * radius, so that the pool is centred in the cluster and not on an intercept at its edge, such as a Moon intercept
 * before parallax is known. Strictly more, so the first of equals is kept.
 */
static uint32_t find_densest_intercept(const double coarseSquared, const double fineSquared) {
    uint32_t best = 0;
    uint32_t bestCoarse = 0;
    uint32_t bestFine = 0;

    for (uint32_t candidate = 0; candidate < interceptCount; candidate++) {
        uint32_t coarse = 0;
        uint32_t fine = 0;
        count_near_pairs(intercepts[candidate].location, coarseSquared, fineSquared, &coarse, &fine);

        if (coarse > bestCoarse || (coarse == bestCoarse && fine > bestFine)) {
            best = candidate;
            bestCoarse = coarse;
            bestFine = fine;
        }
    }

    return best;
}

// The normalised mean of the active intercepts, and how many there are
static Vector3D pool_mean(uint32_t *count) {
    Vector3D sum = { .x = 0, .y = 0, .z = 0 };
    *count = 0;

    for (uint32_t i = 0; i < interceptCount; i++) {
        sum += intercepts[i].active ? intercepts[i].location : Vector3D{ .x = 0, .y = 0, .z = 0 };
        *count += intercepts[i].active ? 1 : 0;
    }

    return unit(sum);
}

/*
 * The geometry check only keeps the two intercepts of a pair about the coarse radius apart, so both can be in the
 * pool. Two sights give one position: of the two, the one farther from the pool mean is left out.
 */
static void drop_far_twins(const Vector3D &mean) {
    for (uint32_t i = 0; i + 1 < interceptCount; i += 2) {
        intercept_t *first = &intercepts[i];
        intercept_t *second = &intercepts[i + 1];

        if (!first->active || !second->active) {
            continue;
        }

        const bool firstFarther = distance_squared(first->location, mean) > distance_squared(second->location, mean);
        intercept_t *farther = firstFarther ? first : second;
        const intercept_t *nearer = firstFarther ? second : first;
        farther->active = false;

        LOG_STATUS("Intercept %u left out of the pool: intercept %u of the same pair is nearer the pool mean",
                   (unsigned) farther->number, (unsigned) nearer->number);
    }
}

// Marks the pool as active, and returns the normalised mean of the pool
static Vector3D select_pool(fix_result_t *result) {
    const double coarse_squared = radius_squared(COARSE_RADIUS);
    const uint32_t best = find_densest_intercept(coarse_squared, radius_squared(FINE_FLOOR_RADIUS));

    for (uint32_t i = 0; i < interceptCount; i++) {
        intercept_t *intercept = &intercepts[i];
        intercept->active = distance_squared(intercept->location, intercepts[best].location) <= coarse_squared;
    }

    uint32_t withTwins = 0;
    drop_far_twins(pool_mean(&withTwins));

    const Vector3D estimate = pool_mean(&result->poolCount);
    const position_coords geodetic = position_at_location(estimate);

    LOG_STATUS("Intercept %lu has most pairs within %.0f nm, pool %lu of %lu; mean latitude %.6f geodetic, "
               "longitude %.6f", (unsigned long) best, COARSE_RADIUS, (unsigned long) result->poolCount,
               (unsigned long) interceptCount, geodetic.latitude, geodetic.longitude);

    return estimate;
}

// Observations in no pool intercept are marked INACCURATE
static void judge_sights(fix_result_t *result) {
    for (uint32_t s = 0; s < sightCount; s++) {
        bool used = false;

        for (uint32_t i = 0; i < interceptCount; i++) {
            used = used || (intercepts[i].active && (intercepts[i].left == s || intercepts[i].right == s));
        }

        if (used) {
            continue;
        }

        observation_t *observation = &sights[s].observation;

        LOG_ERROR("ER0448", "Observation %lu is not in any pool intercept: %s, sight %.4f degrees, limb %d",
                  (unsigned long) (sights[s].number + 1), starNames.getName(observation->step0.body).buffer,
                  rad2deg(observation->step0.rawSight), (int) observation->step0.limb);

        observation->state = observation_t::INACCURATE;
        result->inaccurateCount++;
    }
}

static bool wrap_save_intercepts() {
    for (uint32_t i = 0; i < interceptCount; i++) {
        const intercept_t &intercept = intercepts[i];
        uint32_t number = 0;

        const bool added = interceptList.addIntercept(sights[intercept.left].number, sights[intercept.right].number,
                                                      intercept.location, intercept.active, &number);

        if (!added) {
            LOG_ERROR("ER0450", "Intercept %lu could not be saved", (unsigned long) i);
            return false;
        }
    }

    return true;
}

// The step 0 intercepts, the pool in use
static bool save_intercepts() {
    const bool created = interceptList.create();

    if (!created) {
        LOG_ERROR("ER0449", "Intercept list could not be created");
        return false;
    }

    const bool saved = wrap_save_intercepts();
    interceptList.end();

    return saved;
}

// Moves the pool to the front, in order, and drops the rest
static void compact_pool(const fix_result_t *result) {
    uint32_t pool = 0;

    for (uint32_t i = 0; i < interceptCount; i++) {
        intercepts[pool] = intercepts[i];
        pool += intercepts[i].active ? 1 : 0;
    }

    interceptCount = result->poolCount;
}


/*
 * Step 2: iteration
 */

static bool reduce_contributing_sights(const Vector3D &estimate) {
    for (uint32_t s = 0; s < sightCount; s++) {
        if (sights[s].observation.state != observation_t::COMPLETE) {
            continue;
        }

        const bool reduced = reduce_for_fix(&sights[s].observation, estimate);

        if (!reduced) {
            LOG_ERROR("ER0454", "Observation %lu could not be reduced at the estimate",
                      (unsigned long) (sights[s].number + 1));
            return false;
        }
    }

    return true;
}

/*
 * Recomputes the pool intercepts. The pairs were well conditioned, and a reduction at a new location cannot move an
 * intercept far enough for its circles to stop meeting: if that happens, something went very wrong, such as
 * corrupted memory or data, and the calculation is broken off.
 */
static bool refresh_intercepts() {
    for (uint32_t i = 0; i < interceptCount; i++) {
        intercept_t *intercept = &intercepts[i];

        const bool computed = compute_left_intercept(&sights[intercept->left].observation,
                                                     &sights[intercept->right].observation, &intercept->location);

        if (!computed) {
            LOG_ERROR("ER0455", "Intercept %u, observations %lu and %lu, no longer exists",
                      (unsigned) intercept->number, (unsigned long) (sights[intercept->left].number + 1),
                      (unsigned long) (sights[intercept->right].number + 1));
            return false;
        }
    }

    return true;
}

/*
 * The median and 75th percentile (nearest rank) of the squared distances from one pool intercept to the others.
 * Uses the distance buffer, and selects rather than sorts.
 */
static void measure_neighbours(const uint32_t point, double *median, double *quartile) {
    uint32_t others = 0;

    for (uint32_t i = 0; i < interceptCount; i++) {
        if (i == point) {
            continue;
        }

        distances[others] = distance_squared(intercepts[i].location, intercepts[point].location);
        others++;
    }

    if (others == 0) {
        *median = 0;
        *quartile = 0;
        return;
    }

    // ceil(others / 2) and ceil(3 * others / 4), as zero based indices; the second is never before the first
    const uint32_t median_index = (others + 1) / 2 - 1;
    const uint32_t quartile_index = (3 * others + 3) / 4 - 1;

    std::nth_element(distances, distances + median_index, distances + others);
    *median = distances[median_index];

    std::nth_element(distances + median_index, distances + quartile_index, distances + others);
    *quartile = distances[quartile_index];
}

// The pool intercept with the smallest median, then the smallest 75th percentile, then the first
static uint32_t find_most_central(double *bestMedian, double *bestQuartile) {
    uint32_t best = 0;

    measure_neighbours(0, bestMedian, bestQuartile);

    for (uint32_t i = 1; i < interceptCount; i++) {
        double median = 0;
        double quartile = 0;

        measure_neighbours(i, &median, &quartile);

        const bool better = median < *bestMedian || (median == *bestMedian && quartile < *bestQuartile);

        if (better) {
            best = i;
            *bestMedian = median;
            *bestQuartile = quartile;
        }
    }

    return best;
}

// Normalised mean of the pool intercepts within the radius of the centre
static Vector3D average_selection(const uint32_t centre, const double radiusSquared, uint32_t *selectedCount) {
    Vector3D sum = { .x = 0, .y = 0, .z = 0 };
    *selectedCount = 0;

    for (uint32_t i = 0; i < interceptCount; i++) {
        const bool selected = distance_squared(intercepts[i].location, intercepts[centre].location) <= radiusSquared;

        intercepts[i].selected = selected;
        sum += selected ? intercepts[i].location : Vector3D{ .x = 0, .y = 0, .z = 0 };
        *selectedCount += selected ? 1 : 0;
    }

    return unit(sum);
}

typedef decltype(fix_result_t::outcome) fix_outcome_t;

/*
 * The stop rules, for the movement of the estimate in this iteration and the one before. NO_FIX: iterate again.
 * A movement that grows again while small is the sights' precision reached, not a failure: the fix stands.
 */
static fix_outcome_t apply_stop_rules(const uint32_t iteration, const double movement, const double previousMovement) {
    const bool growing = iteration >= 2 && movement > previousMovement;

    if (movement <= CONVERGENCE_TOLERANCE) {
        LOG_STATUS("Stop rule, iteration %lu: converged, moved at most %.2f nm", (unsigned long) iteration,
                   CONVERGENCE_TOLERANCE);
        return fix_result_t::CONVERGED;
    }

    if (growing && movement < SETTLED_MOVEMENT) {
        LOG_STATUS("Stop rule, iteration %lu: settled, moved %.6f nm after %.6f nm, below %.1f nm",
                   (unsigned long) iteration, movement, previousMovement, SETTLED_MOVEMENT);
        return fix_result_t::CONVERGED;
    }

    if (growing) {
        LOG_STATUS("Stop rule, iteration %lu: not converging, moved %.6f nm after %.6f nm",
                   (unsigned long) iteration, movement, previousMovement);
        return fix_result_t::DIVERGED;
    }

    if (iteration == MAX_ITERATIONS) {
        LOG_STATUS("Stop rule, iteration %lu: not converging, still moving", (unsigned long) iteration);
        return fix_result_t::DIVERGED;
    }

    return fix_result_t::NO_FIX;
}

static bool wrap_iterate(Vector3D *estimate, fix_result_t *result) {
    const double floor_squared = radius_squared(FINE_FLOOR_RADIUS);
    double previous_movement = 0;

    for (uint32_t iteration = 1; ; iteration++) {
        const bool reduced = reduce_contributing_sights(*estimate);

        if (!reduced) {
            return false;
        }

        const bool refreshed = refresh_intercepts();

        if (!refreshed) {
            return false;
        }

        double median = 0;
        double quartile = 0;
        const uint32_t centre = find_most_central(&median, &quartile);
        const Vector3D next = average_selection(centre, std::max(median, floor_squared), &result->selectedCount);
        const double movement = great_circle_nm(*estimate, next);
        const position_coords geodetic = position_at_location(next);

        result->iterations = iteration;
        result->lastMovement = movement;
        result->previousMovement = previous_movement;

        LOG_STATUS("Iteration %lu: intercept %u most central, median %.3f nm, 75%% %.3f nm; %lu of %lu averaged, "
                   "moved %.6f nm (%.3f m), latitude %.6f geodetic, longitude %.6f", (unsigned long) iteration,
                   (unsigned) intercepts[centre].number, squared_to_nm(median), squared_to_nm(quartile),
                   (unsigned long) result->selectedCount, (unsigned long) interceptCount, movement,
                   movement * 1852.0, geodetic.latitude, geodetic.longitude);

        uint32_t fixNumber = 0;

        const bool added = fixList.addFix(result->selectedCount, next, &fixNumber);

        if (!added) {
            LOG_ERROR("ER0453", "Fix of iteration %lu could not be saved", (unsigned long) iteration);
            return false;
        }

        *estimate = next;

        // The first rule to apply decides the outcome
        const fix_outcome_t verdict = apply_stop_rules(iteration, movement, previous_movement);
        result->outcome = result->outcome == fix_result_t::NO_FIX ? verdict : result->outcome;

        if (result->outcome != fix_result_t::NO_FIX && !RUN_ALL_ITERATIONS) {
            return true;
        }

        if (iteration == MAX_ITERATIONS) {
            return true;
        }

        previous_movement = movement;
    }
}

// Complete observations in no intercept averaged in the last iteration are marked SUSPECT
static void judge_selected_sights(fix_result_t *result) {
    for (uint32_t s = 0; s < sightCount; s++) {
        bool selected = false;

        for (uint32_t i = 0; i < interceptCount; i++) {
            selected = selected || (intercepts[i].selected && (intercepts[i].left == s || intercepts[i].right == s));
        }

        observation_t *observation = &sights[s].observation;

        if (selected || observation->state != observation_t::COMPLETE) {
            continue;
        }

        LOG_ERROR("ER0457", "Observation %lu is in no averaged intercept: %s, sight %.4f degrees, limb %d",
                  (unsigned long) (sights[s].number + 1), starNames.getName(observation->step0.body).buffer,
                  rad2deg(observation->step0.rawSight), (int) observation->step0.limb);

        observation->state = observation_t::SUSPECT;
        result->suspectCount++;
    }
}

// Iterates from the step 1 estimate, which is fix 0
static bool iterate(Vector3D *estimate, fix_result_t *result) {
    distances = static_cast<double *>(allocate(interceptCount * sizeof(double), "distances"));

    if (distances == nullptr) {
        return false;
    }

    const bool created = fixList.create();

    if (!created) {
        LOG_ERROR("ER0451", "Fix list could not be created");
        return false;
    }

    uint32_t fixNumber = 0;

    const bool added = fixList.addFix(result->poolCount, *estimate, &fixNumber);

    if (!added) {
        LOG_ERROR("ER0452", "Fix of the pool could not be saved");
        fixList.end();
        return false;
    }

    const bool iterated = wrap_iterate(estimate, result);
    fixList.end();

    return iterated;
}



/*
 * Step 3: quality figures. All pool intercepts are measured from the final position, not only the averaged ones:
 * those were cut off at the selection radius, which would hide a tail
 */

static void measure_spread(const Vector3D &position, fix_result_t *result) {
    for (uint32_t i = 0; i < interceptCount; i++) {
        distances[i] = distance_squared(intercepts[i].location, position);
    }

    // ceil(n / 2) and ceil(3 * n / 4), as zero based indices; the pool is never empty here
    const uint32_t median_index = (interceptCount + 1) / 2 - 1;
    const uint32_t quartile_index = (3 * interceptCount + 3) / 4 - 1;

    std::nth_element(distances, distances + median_index, distances + interceptCount);
    result->cep50 = squared_to_arc_nm(distances[median_index]);

    std::nth_element(distances + median_index, distances + quartile_index, distances + interceptCount);
    result->cep75 = squared_to_arc_nm(distances[quartile_index]);

    result->shapeRatio = result->cep50 < ZERO_CEP ? 0 : result->cep75 / result->cep50;
}

// The residual of a sight reduced at the position, nm: positive if the position is too far from the body
static double residual_at(const observation_t &observation, const Vector3D &position) {
    // Against the circle of position at the time of the fix
    const Vector3D &advanced = observation.step8.groundLocation;
    const double computed_zenith_angle = atan2(norm(cross(position, advanced)), dot(position, advanced));

    return (computed_zenith_angle - observation.step7.zenithAngle) / RADIANS_PER_NM;
}

// A sight against the fix: its residual, and the direction to its body, north and east
typedef struct bearing_residual_t {
    double residual;        // nm
    double north;
    double east;
} bearing_residual_t;

// Reduced in a copy: the sight keeps its state and reduction
static bool reduce_copy(const sight_t &sight, const Vector3D &position, bearing_residual_t *line) {
    countingObservation = sight.observation;
    countingObservation.state = observation_t::COMPLETE;
    const bool reduced = reduce_for_fix(&countingObservation, position);

    if (!reduced) {
        LOG_ERROR("ER0468", "Observation %lu could not be reduced to hold the Moon against the stars",
                  (unsigned long) (sight.number + 1));
        return false;
    }

    const double azimuth = countingObservation.step1.almanac.step0.trueAzimuth;
    *line = { residual_at(countingObservation, position), cos(azimuth), sin(azimuth) };

    return true;
}

/*
 * Holds the Moon against the fix of the stars alone: the Moon may have been averaged into the estimate, so the least
 * squares fix of the stars' lines is taken, close to it, and the Moon's residual from there. Moon sights that agree
 * are judged by their mean, against a limit the lower the more they are. Of others every one must be off, the nearest
 * too: with one off and one not, that sight is bad, and the time is not
 */
static void judge_moon(const Vector3D &estimate, fix_result_t *result) {
    if (result->outcome != fix_result_t::CONVERGED) {
        return;
    }

    bearing_residual_t line;
    uint32_t stars = 0;
    uint32_t moons = 0;
    double nn = 0, ne = 0, ee = 0, nr = 0, er = 0, rr = 0;

    for (uint32_t s = 0; s < sightCount; s++) {
        const observation_t &observation = sights[s].observation;
        moons += observation.step0.body == SOLAR_MOON ? 1 : 0;

        if (!IS_STAR(observation.step0.body) || observation.state != observation_t::COMPLETE) {
            continue;
        }

        if (!reduce_copy(sights[s], estimate, &line)) {
            return;
        }

        stars++;
        nn += line.north * line.north;
        ne += line.north * line.east;
        ee += line.east * line.east;
        nr += line.north * line.residual;
        er += line.east * line.residual;
        rr += line.residual * line.residual;
    }

    const double determinant = nn * ee - ne * ne;

    if (moons == 0 || stars < MOON_MIN_STARS || determinant < MOON_MIN_SPREAD * stars * stars) {
        return;
    }

    const double north = (ee * nr - ne * er) / determinant;
    const double east = (nn * er - ne * nr) / determinant;
    const double scatter = sqrt(std::max(0.0, rr - north * nr - east * er) / (stars - 2));
    double nearest = INFINITY;
    double sum = 0;
    double squares = 0;
    double variance = 0;    // Of the fix of the stars along the Moon's line, the most of any sight, in sight variances

    for (uint32_t s = 0; s < sightCount; s++) {
        if (sights[s].observation.step0.body != SOLAR_MOON) {
            continue;
        }

        if (!reduce_copy(sights[s], estimate, &line)) {
            return;
        }

        const double off = line.residual - north * line.north - east * line.east;
        nearest = fabs(off) < fabs(nearest) ? off : nearest;
        sum += off;
        squares += off * off;
        variance = std::max(variance, (ee * line.north * line.north - 2 * ne * line.north * line.east +
                                       nn * line.east * line.east) / determinant);
    }

    const double mean = sum / moons;
    const double spread = moons > 1 ? sqrt(std::max(0.0, squares - sum * mean) / (moons - 1)) : 0;
    const bool agree = spread <= MOON_AGREE * fabs(mean);
    const double off = agree ? mean : nearest;
    const double together = agree ? moons : 1;
    const double floor = std::max(MOON_OFF_FLOOR / sqrt(together), MOON_OFF_LEAST_FLOOR);
    const double limit = std::max(floor, MOON_OFF_SCATTER * scatter * sqrt(1 / together + variance));

    LOG_STATUS("The Moon, %lu sights, %s: %+.2f nm off the fix of %lu stars, scatter %.2f nm, limit %.2f nm",
               (unsigned long) moons, agree ? "together" : "the nearest", off, (unsigned long) stars, scatter, limit);

    if (fabs(off) <= limit) {
        return;
    }

    LOG_STATUS("The stars agree and the Moon does not: the time or the date may be wrong, or the Moon sights");
    result->shape = fix_result_t::MOON_OFF;
    result->moonOff = off;
    result->legendary = false;
}

// The shape verdict and legendary, of a converged fix only
static void judge_fix(const double shapeRatioThreshold, fix_result_t *result) {
    if (result->outcome != fix_result_t::CONVERGED) {
        return;
    }

    result->shape =
        result->poolCount < MIN_POINTS_FOR_SHAPE ? fix_result_t::TOO_FEW_TO_JUDGE :
        result->cep50 < ZERO_CEP ? fix_result_t::CONSISTENT :
        result->shapeRatio <= shapeRatioThreshold ? fix_result_t::CONSISTENT : fix_result_t::HEAVY_TAIL;

    result->legendary = result->shape == fix_result_t::CONSISTENT && result->cep75 <= LEGENDARY_RADIUS &&
                        result->usedCount >= LEGENDARY_MIN_SIGHTS;
}

static void log_quality(const double shapeRatioThreshold, const fix_result_t &result) {
    static const char *const shapes[] = { "not judged", "too few to judge", "consistent", "heavy tail", "the Moon off" };

    LOG_STATUS("Fix quality: CEP50 %.3f nm, CEP75 %.3f nm over %lu pool intercepts, ratio %.3f against %.2f, %s%s; "
               "%lu of %lu sights used", result.cep50, result.cep75, (unsigned long) result.poolCount,
               result.shapeRatio, shapeRatioThreshold, shapes[result.shape], result.legendary ? ", legendary" : "",
               (unsigned long) result.usedCount, (unsigned long) result.sightCount);
}


static bool wrap_calculate_fix(const double shapeRatioThreshold, fix_result_t *result) {
    const bool loaded = load_sights(result);

    if (!loaded) {
        return false;
    }

    if (sightCount < 2) {
        LOG_STATUS("%lu sights, no intercepts possible", (unsigned long) sightCount);
        return save_sights();
    }

    set_runs(result);

    if (result->runDistance > FIX_MAX_RUN) {
        LOG_STATUS("Run of %.2f nm from the earliest sight to the latest, beyond %.0f nm: no fix", result->runDistance,
                   FIX_MAX_RUN);
        result->outcome = fix_result_t::RUN_TOO_LONG;
        return save_sights();
    }

    const bool advanced = advance_sights();

    if (!advanced) {
        return false;
    }

    // Both intercepts of every pair, the most there can be
    const uint32_t maximumIntercepts = sightCount * (sightCount - 1);

    intercepts = static_cast<intercept_t *>(allocate(maximumIntercepts * sizeof(intercept_t), "intercepts"));

    if (intercepts == nullptr) {
        return false;
    }

    compute_all_intercepts(result);
    result->interceptCount = interceptCount;

    if (interceptCount == 0) {
        LOG_STATUS("No pair of sights in general position, no intercepts");
        return save_sights();
    }

    Vector3D estimate = select_pool(result);
    judge_sights(result);

    const bool interceptsSaved = save_intercepts();

    if (!interceptsSaved) {
        return false;
    }

    compact_pool(result);

    const bool iterated = iterate(&estimate, result);

    if (!iterated) {
        return false;
    }

    judge_selected_sights(result);
    result->usedCount = result->sightCount - result->inaccurateCount - result->suspectCount;

    measure_spread(estimate, result);
    judge_fix(shapeRatioThreshold, result);
    judge_moon(estimate, result);
    log_quality(shapeRatioThreshold, *result);

    const bool sightsSaved = save_sights();

    if (!sightsSaved) {
        return false;
    }

    result->position = position_at_location(estimate);

    return true;
}


/*
 * The result log: every observation in the list, the pool intercepts, and the result, see ResultLog
 */

static double wrap_angle(const double radians) {
    return radians < 0 ? radians + 2 * M_PI : radians;
}

/*
 * An observation as entered, and, if there is a fix and the observation was in the calculation, its reduction at
 * the fix. The observation is reduced in place, so it must be a copy.
 */
static result_observation_t describe_observation(const uint32_t number, observation_t *observation,
                                                 const fix_result_t &result) {
    result_observation_t entry;

    entry.number = number;
    entry.state = observation->state;
    entry.body = observation->step0.body;
    entry.time = observation->step0.timepoint;
    entry.rawSight = observation->step0.rawSight;
    entry.limb = observation->step0.limb;
    entry.indexCompensation = observation->step0.indexCompensation;
    entry.heightOfEye = observation->step0.heightOfEye;

    // Kept: the name is in the returned value, and a pointer into a temporary would dangle
    const file_string bodyName = starNames.getName(entry.body);
    const char *name = bodyName.buffer;
    const char *verdict =
        entry.state == observation_t::COMPLETE ? "used" :
        entry.state == observation_t::SUSPECT ? "suspect" :
        entry.state == observation_t::INACCURATE ? "inaccurate" :
        entry.state == observation_t::EXCLUDED ? "excluded" : "not complete";

    const bool positioned = result.outcome == fix_result_t::CONVERGED || result.outcome == fix_result_t::DIVERGED;

    if (!positioned || !is_reduced(*observation)) {
        LOG_STATUS("Observation %lu, %s, %s: not reduced at the fix", (unsigned long) (number + 1), name, verdict);
        return entry;
    }

    // Inaccurate sights were left at the earlier location; all are reduced at the fix itself
    observation->state = observation_t::COMPLETE;
    const bool reduced = reduce_for_fix(observation, result.position.location);

    if (!reduced) {
        LOG_ERROR("ER0458", "Observation %lu could not be reduced at the fix for the result log",
                  (unsigned long) (number + 1));
        return entry;
    }

    const almanac_t &almanac = observation->step1.almanac;
    const Vector3D &ofDate = almanac.step10.directionOfDate;
    const Vector3D &ground = almanac.step11.groundLocation;

    // The navigator's Ho, which a hand reduction from the GHA and declination at the fix meets
    entry.observedAltitude = observation->step5.bodyCenterAltitude;
    entry.azimuth = almanac.step0.trueAzimuth;
    entry.rightAscension = wrap_angle(atan2(ofDate.y, ofDate.x));
    entry.declination = atan2(ofDate.z, sqrt(ofDate.x * ofDate.x + ofDate.y * ofDate.y));
    entry.greenwichHourAngle = wrap_angle(-atan2(ground.y, ground.x));
    entry.residual = residual_at(*observation, result.position.location);

    LOG_STATUS("Observation %lu, %s, %s: azimuth %.1f, sight %.4f, geocentric altitude %.4f, residual %+.2f nm",
               (unsigned long) (number + 1), name, verdict, rad2deg(entry.azimuth), rad2deg(entry.rawSight),
               rad2deg(entry.observedAltitude), entry.residual);

    return entry;
}

// Compared to the second, as far as the result log keeps time
static bool is_earlier(const timepoint_t &a, const timepoint_t &b) {
    const uint32_t a_date = (a.year * 100 + a.month) * 100 + a.day;
    const uint32_t b_date = (b.year * 100 + b.month) * 100 + b.day;
    const uint32_t a_time = (a.hour * 60 + a.minute) * 60 + a.second;
    const uint32_t b_time = (b.hour * 60 + b.minute) * 60 + b.second;

    return a_date < b_date || (a_date == b_date && a_time < b_time);
}

// Also finds the earliest observation: the observations need not have been entered in order
static bool log_observations(ResultLog &log, const fix_result_t &result, timepoint_t *earliest) {
    const uint32_t observationCount = observationList.getObservationCount();

    for (uint32_t number = 0; number < observationCount; number++) {
        const bool fetched = observationList.getObservation(number, &countingObservation);

        if (!fetched) {
            LOG_ERROR("ER0459", "Observation %lu could not be read for the result log", (unsigned long) (number + 1));
            return false;
        }

        const result_observation_t entry = describe_observation(number, &countingObservation, result);
        *earliest = number == 0 || is_earlier(entry.time, *earliest) ? entry.time : *earliest;

        const bool appended = log.observations.append(entry);

        if (!appended) {
            return false;
        }
    }

    return true;
}

// The pool, compacted, at the final locations; none if the calculation stopped before the pool was made
static bool log_intercepts(ResultLog &log, const fix_result_t &result) {
    for (uint32_t i = 0; i < result.poolCount; i++) {
        result_intercept_t entry;

        entry.leftObservation = sights[intercepts[i].left].number;
        entry.rightObservation = sights[intercepts[i].right].number;
        entry.averaged = intercepts[i].selected;
        entry.location = intercepts[i].location;

        const bool appended = log.intercepts.append(entry);

        if (!appended) {
            return false;
        }
    }

    return true;
}

static bool wrap_log_result(ResultLog &log, const fix_result_t &result) {
    result_entry_t entry;

    entry.fix = result;
    entry.firstObservation = log.observations.getCount();
    entry.firstIntercept = log.intercepts.getCount();

    const bool observationsLogged = log_observations(log, result, &entry.earliestObservation);

    if (!observationsLogged) {
        return false;
    }

    const bool interceptsLogged = log_intercepts(log, result);

    if (!interceptsLogged) {
        return false;
    }

    entry.observationCount = log.observations.getCount() - entry.firstObservation;
    entry.interceptCount = log.intercepts.getCount() - entry.firstIntercept;

    const bool resultAppended = log.results.append(entry);

    if (!resultAppended) {
        return false;
    }

    const bool committed = log.commit();

    if (!committed) {
        return false;
    }

    LOG_STATUS("Result %lu logged: %lu observations from %lu, %lu intercepts from %lu",
               (unsigned long) (log.results.getCount() - 1), (unsigned long) entry.observationCount,
               (unsigned long) entry.firstObservation, (unsigned long) entry.interceptCount,
               (unsigned long) entry.firstIntercept);

    return true;
}

// Into the history in use first, then from there to every other place of the result log
static bool log_result(const fix_result_t &result) {
    ResultLog &history = resultLogs[result_log_history()];
    const bool opened = history.begin();

    if (!opened) {
        LOG_ERROR("ER0460", "Result log could not be opened");
        return false;
    }

    const bool written = wrap_log_result(history, result);
    const bool spread = written && spread_result(history);
    history.end();

    // Written to the history: logged, even if a copy could not be made, which the file check finds
    const bool logged = written;

    if (written && !spread) {
        LOG_ERROR("ER0467", "Result logged, but not copied to every place of the result log");
    }

    if (!logged) {
        LOG_ERROR("ER0461", "Result could not be logged");
    }

    return logged;
}


bool calculate_fix(const double shapeRatioThreshold, const double runCourse, const double runSpeed,
                   fix_result_t *result) {
    *result = fix_result_t();
    result->shapeRatioThreshold = shapeRatioThreshold;
    result->runCourse = runCourse;
    result->runSpeed = runSpeed;

    const uint32_t started = micros();
    const bool calculated = wrap_calculate_fix(shapeRatioThreshold, result);

    // Needs the working memory, so before it is freed
    if (calculated) {
        result->logged = log_result(*result);
    }

    free_working_memory();

    LOG_STATUS("Fix calculation took %lu us", (unsigned long) (micros() - started));

    return calculated;
}

bool calculate_two_sight_fix(const uint32_t leftNumber, const uint32_t rightNumber, const double shapeRatioThreshold,
                             const double runCourse, const double runSpeed, fix_result_t *result) {
    hand.given = true;
    hand.left = leftNumber;
    hand.right = rightNumber;

    const bool calculated = calculate_fix(shapeRatioThreshold, runCourse, runSpeed, result);
    hand = fix_hand_t();

    return calculated;
}
