#include "lunar_distance.h"
#include "ephemeris_files.h"
#include "stars_calc.h"
#include "stars_horizon.h"
#include <geodesy.h>
#include <logging.h>
#include <vector.h>

static constexpr double DAY_SECONDS = 86400;

// The step over which the rate of the distance is taken, seconds: the Moon moves some 30" in it, the rate's curvature
// is lost in the second order
static constexpr double RATE_STEP = 60;

// Of the time solved for: a step under half a second is the end, at whole seconds as the almanac takes the time
static constexpr int SOLVE_STEPS = 12;
static constexpr double SOLVED_SECONDS = 0.5;

// The position moved by this to see what an error in it costs, nm
static constexpr double POSITION_OFF_NM = 10;

// The outline's point of contact is looked for this far either side of the centres' great circle, radians: the
// refraction turns it by far less
static constexpr double CONTACT_SPREAD = 0.5;
static constexpr int CONTACT_STEPS = 40;

// The Sun's near limb and the Moon's, found in turn: each round brings the pair closer by a factor of the discs' sizes
// to their distance, some 1/40, so three leave nothing
static constexpr int SUN_ROUNDS = 3;

static constexpr Vector3D UP = { 0, 0, 1 };
static constexpr Vector3D NORTH = { 0, 1, 0 };

// A body as seen from the location, in its horizon: east, north, up. Unit vectors
typedef struct seen_t {
    Vector3D geometric = {};    // Topocentric, with aberration, without refraction
    Vector3D apparent = {};     // Refracted, where the eye sees it
    double radius = 0;          // Angular, topocentric
    double altitude = 0;        // Apparent; geometric below the lowest refraction is known for
} seen_t;

// A disc's outline, unrefracted: its centre and two directions across it, at right angles
typedef struct disc_t {
    Vector3D centre = {};
    Vector3D across = {};
    Vector3D along = {};
    double radius = 0;
} disc_t;


static double angle_between(const Vector3D &a, const Vector3D &b) {
    return atan2(norm(cross(a, b)), dot(a, b));
}

// Lifted by the refraction at its own altitude, its azimuth kept. Overhead there is none
static Vector3D refracted(const Vector3D &direction) {
    const double horizontal = hypot(direction.x, direction.y);
    const double altitude = atan2(direction.z, horizontal);
    const double lifted = altitude + refraction_at_geometric_altitude(altitude);

    if (horizontal == 0) {
        return direction;
    }

    return { .x = cos(lifted) * direction.x / horizontal, .y = cos(lifted) * direction.y / horizontal,
             .z = sin(lifted) };
}

// The direction from the centre of the disc towards target, along the sky, as an angle around the centre
static double angle_towards(const disc_t &disc, const Vector3D &target) {
    const Vector3D tangent = target - dot(target, disc.centre) * disc.centre;

    return atan2(dot(tangent, disc.along), dot(tangent, disc.across));
}

// The outline's point at an angle around the centre, refracted
static Vector3D outline_point(const disc_t &disc, const double angle) {
    const Vector3D rim = cos(angle) * disc.across + sin(angle) * disc.along;

    return refracted(cos(disc.radius) * disc.centre + sin(disc.radius) * rim);
}

static disc_t disc_of(const seen_t &seen) {
    disc_t disc;
    const Vector3D side = cross(seen.geometric, UP);
    // Overhead, the horizontal direction across is any: north's is taken
    const bool overhead = norm(side) < 1e-12;

    disc.centre = seen.geometric;
    disc.across = unit(overhead ? cross(seen.geometric, NORTH) : side);
    disc.along = cross(disc.centre, disc.across);
    disc.radius = seen.radius;
    return disc;
}

/*
 * The point of the outline nearest target, or farthest from it, by golden section around the centres' great circle.
 * The distance along the outline has one turning point either side, so the section finds it
 */
static Vector3D contact(const disc_t &disc, const Vector3D &target, const bool farthest) {
    const double golden = (sqrt(5.0) - 1) / 2;
    const double middle = angle_towards(disc, target) + (farthest ? M_PI : 0);
    const double sign = farthest ? -1 : 1;
    double low = middle - CONTACT_SPREAD;
    double high = middle + CONTACT_SPREAD;

    for (int i = 0; i < CONTACT_STEPS; i++) {
        const double left = high - golden * (high - low);
        const double right = low + golden * (high - low);
        const bool leftCloser = sign * angle_between(outline_point(disc, left), target) <
                                sign * angle_between(outline_point(disc, right), target);

        high = leftCloser ? right : high;
        low = leftCloser ? low : left;
    }

    return outline_point(disc, (low + high) / 2);
}

static bool seen_from(const uint8_t body, const double julianDate, const Vector3D &location, seen_t *seen) {
    almanac_t almanac;
    step0_set_time_body(&almanac, time_at(julianDate), body, { 0, 0, 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0480", "Lunar distance: body %u could not be computed, reason %u", (unsigned) body,
                  (unsigned) almanac.reason);
        return false;
    }

    horizon_position_t horizon;
    const bool placed = compute_horizon_position(&almanac, location, 0, &horizon);

    // At a pole the azimuth, and with it the horizon's axes, is not defined
    if (!placed || isnan(horizon.azimuth)) {
        LOG_ERROR("ER0481", "Lunar distance: body %u could not be placed for the observer", (unsigned) body);
        return false;
    }

    const double altitude = horizon.geometricAltitude;
    seen->geometric = { .x = cos(altitude) * sin(horizon.azimuth), .y = cos(altitude) * cos(horizon.azimuth),
                        .z = sin(altitude) };
    seen->apparent = refracted(seen->geometric);
    seen->radius = almanac.step8.angularRadius;
    seen->altitude = horizon.observable ? horizon.apparentAltitude : altitude;
    return true;
}

// The unit tangent at from, along the sky towards to
static Vector3D towards(const Vector3D &from, const Vector3D &to) {
    return unit(to - dot(to, from) * from);
}

double sky_clock_angle(const Vector3D &centre, const Vector3D &body) {
    const Vector3D right = cross(centre, UP);
    const double across = norm(right);

    if (across < 1e-9) {
        return 0;
    }

    const Vector3D up = unit(UP - dot(UP, centre) * centre);
    const Vector3D toBody = body - dot(body, centre) * centre;
    const double angle = atan2(dot(toBody, right * (1 / across)), dot(toBody, up));
    return angle < 0 ? angle + 2 * M_PI : angle;
}

uint8_t clock_hour(const double clock) {
    const long hour = lround(clock / (M_PI / 6)) % 12;
    return (uint8_t) (hour == 0 ? 12 : hour);
}

/*
 * The distance between the Moon and a body, seen; the Sun's as seen too, for the bright limb. A held limb is taken as
 * it is, lit or not: its horn margin is then negative on the dark side
 */
static void distance_between(const seen_t &moon, const seen_t &sun, const seen_t &body, const bool bodyIsSun,
                             const lunar_limb_t limb, lunar_distance_t *distance) {
    const double cosine = dot(towards(moon.geometric, body.geometric), towards(moon.geometric, sun.geometric));
    const bool farLimb = limb == LUNAR_LIMB_FAR || (limb == LUNAR_LIMB_BRIGHT && !bodyIsSun && cosine < 0);
    const double contactCosine = farLimb ? -cosine : cosine;
    const disc_t moonDisc = disc_of(moon);

    distance->farLimb = farLimb;
    distance->hornMargin = asin(fmax(-1.0, fmin(1.0, bodyIsSun ? 1.0 : contactCosine)));
    distance->centreDistance = angle_between(moon.apparent, body.apparent);
    distance->moonAltitude = moon.altitude;
    distance->bodyAltitude = body.altitude;
    distance->moonRadius = moon.radius;
    distance->clock = sky_clock_angle(moon.apparent, body.apparent);

    if (!bodyIsSun) {
        distance->distance = angle_between(contact(moonDisc, body.apparent, farLimb), body.apparent);
        return;
    }

    // The near limbs of both, each the point of its outline nearest the other's
    const disc_t sunDisc = disc_of(body);
    Vector3D sunPoint = body.apparent;
    Vector3D moonPoint = moon.apparent;

    for (int i = 0; i < SUN_ROUNDS; i++) {
        moonPoint = contact(moonDisc, sunPoint, false);
        sunPoint = contact(sunDisc, moonPoint, false);
    }

    distance->distance = angle_between(moonPoint, sunPoint);
}

// Both high enough for their refraction to be known well
static bool high_enough(const seen_t &moon, const seen_t &body) {
    return moon.altitude >= LUNAR_LOWEST_ALTITUDE && body.altitude >= LUNAR_LOWEST_ALTITUDE;
}

bool lunar_distance_at(const uint8_t body, const double julianDate, const Vector3D &location, const lunar_limb_t limb,
                       lunar_distance_t *distance) {
    seen_t moon;
    seen_t sun;
    seen_t other;
    const bool bodyIsSun = body == SOLAR_SUN;

    const bool moonSeen = seen_from(SOLAR_MOON, julianDate, location, &moon);
    const bool sunSeen = moonSeen && seen_from(SOLAR_SUN, julianDate, location, &sun);
    const bool bodySeen = sunSeen && (bodyIsSun || seen_from(body, julianDate, location, &other));

    if (!bodySeen) {
        return false;
    }

    const seen_t &measured = bodyIsSun ? sun : other;

    if (!high_enough(moon, measured)) {
        return false;
    }

    distance_between(moon, sun, measured, bodyIsSun, limb, distance);
    return true;
}

static double whole_second(const double julianDate) {
    return round(julianDate * DAY_SECONDS) / DAY_SECONDS;
}

// The distance at a time less the measured, radians; false if it could not be had
static bool offset_at(const uint8_t body, const double julianDate, const Vector3D &location, const lunar_limb_t limb,
                      const double measured, double *offset) {
    lunar_distance_t distance;
    const bool found = lunar_distance_at(body, julianDate, location, limb, &distance);

    *offset = found ? distance.distance - measured : 0;
    return found;
}

/*
 * The time by the secant method, from the watch's and a minute after: the distance is close to straight in the time
 * over hours, so it takes three or four steps. At whole seconds, as the almanac takes the time
 */
static bool solve_time(const uint8_t body, const double measured, const double watch, const Vector3D &location,
                       const lunar_limb_t limb, lunar_time_t *result) {
    double before = watch;
    double after = watch + RATE_STEP / DAY_SECONDS;
    double offsetBefore = 0;
    double offsetAfter = 0;

    const bool started = offset_at(body, before, location, limb, measured, &offsetBefore) &&
                         offset_at(body, after, location, limb, measured, &offsetAfter);

    if (!started) {
        result->outcome = lunar_time_t::NOT_PLACED;
        return false;
    }

    for (int i = 0; i < SOLVE_STEPS; i++) {
        const double slope = (offsetAfter - offsetBefore) / ((after - before) * DAY_SECONDS);

        if (fabs(slope) < LUNAR_SLOWEST_RATE) {
            result->outcome = lunar_time_t::TOO_SLOW;
            return false;
        }

        const double next = whole_second(after - offsetAfter / slope / DAY_SECONDS);

        if (fabs(next - watch) * DAY_SECONDS > LUNAR_SEARCH_SECONDS) {
            result->outcome = lunar_time_t::NOT_FOUND;
            return false;
        }

        if (fabs(next - after) * DAY_SECONDS < SOLVED_SECONDS) {
            result->julianDate = after;
            return true;
        }

        before = after;
        offsetBefore = offsetAfter;
        after = next;

        const bool stepped = offset_at(body, after, location, limb, measured, &offsetAfter);

        if (!stepped) {
            result->outcome = lunar_time_t::NOT_PLACED;
            return false;
        }
    }

    LOG_ERROR("ER0482", "Lunar distance: the time did not settle in %d steps", SOLVE_STEPS);
    result->outcome = lunar_time_t::NOT_FOUND;
    return false;
}

// The rate of the distance at the time found, and what a position 10 nm off moves the time by, the worst way
static bool worth_of(const uint8_t body, const position_coords &position, const lunar_limb_t limb,
                     lunar_time_t *result) {
    const double step = RATE_STEP / DAY_SECONDS;
    const double degreesOff = POSITION_OFF_NM / 60;
    const double latitudeRadians = position.latitude * M_PI / 180;
    const Vector3D north = position_at_lat_lon(position.latitude + degreesOff, position.longitude).location;
    const Vector3D east = position_at_lat_lon(position.latitude,
                                              position.longitude + degreesOff / cos(latitudeRadians)).location;
    double earlier = 0;
    double later = 0;
    double northward = 0;
    double eastward = 0;

    const bool found = offset_at(body, result->julianDate - step, position.location, limb, 0, &earlier) &&
                       offset_at(body, result->julianDate + step, position.location, limb, 0, &later) &&
                       offset_at(body, result->julianDate, north, limb, 0, &northward) &&
                       offset_at(body, result->julianDate, east, limb, 0, &eastward);

    if (!found) {
        result->outcome = lunar_time_t::NOT_PLACED;
        return false;
    }

    result->rate = (later - earlier) / (2 * RATE_STEP);
    const double moved = hypot(northward - result->at.distance, eastward - result->at.distance);

    // The distance is a linear form in a small shift of the position: its largest change is the length of its gradient
    result->positionSeconds = fabs(result->rate) > 0 ? moved / fabs(result->rate) : INFINITY;
    return true;
}

bool lunar_time(const uint8_t body, const double measured, const double watchJulianDate,
                const position_coords &position, lunar_time_t *result) {
    *result = lunar_time_t{};

    if (body == SOLAR_MOON) {
        result->outcome = lunar_time_t::SAME_BODY;
        return false;
    }

    lunar_distance_t atWatch;
    const bool placed = lunar_distance_at(body, watchJulianDate, position.location, LUNAR_LIMB_BRIGHT, &atWatch);

    if (!placed) {
        result->outcome = lunar_time_t::NOT_PLACED;
        return false;
    }

    // The limb held as it is at the watch's time: it cannot change sides in the hours the solving may move
    const lunar_limb_t limb = atWatch.farLimb ? LUNAR_LIMB_FAR : LUNAR_LIMB_NEAR;
    const bool solved = solve_time(body, measured, watchJulianDate, position.location, limb, result);

    if (!solved) {
        LOG_STATUS("Lunar distance: no time found, outcome %u", (unsigned) result->outcome);
        return false;
    }

    const bool at = lunar_distance_at(body, result->julianDate, position.location, limb, &result->at);
    const bool worth = at && worth_of(body, position, limb, result);

    if (!worth) {
        result->outcome = lunar_time_t::NOT_PLACED;
        return false;
    }

    if (fabs(result->rate) < LUNAR_SLOWEST_RATE) {
        result->outcome = lunar_time_t::TOO_SLOW;
        return false;
    }

    result->outcome = lunar_time_t::FOUND;
    LOG_STATUS("Lunar distance: body %u, %.1f s from the watch, %.2f'/h, 10 nm worth %.1f s", (unsigned) body,
               (result->julianDate - watchJulianDate) * DAY_SECONDS, result->rate * 180 / M_PI * 60 * 3600,
               result->positionSeconds);
    return true;
}

// Into the list, the fastest first; the slowest falls off a full list
// Whether it was kept: among the fastest while there is room, else faster than the slowest
static bool keep_fastest(const lunar_pair_t &pair, lunar_pair_t *pairs, uint32_t *count, const uint32_t capacity) {
    uint32_t at = *count < capacity ? *count : capacity;

    while (at > 0 && fabs(pairs[at - 1].rate) < fabs(pair.rate)) {
        if (at < capacity) {
            pairs[at] = pairs[at - 1];
        }
        at--;
    }

    if (at >= capacity) {
        return false;
    }

    pairs[at] = pair;
    *count += *count < capacity ? 1 : 0;
    return true;
}

// One body as a pair with the Moon, kept if it is a good one; whether it was
static bool try_pair(const uint8_t body, const double julianDate, const Vector3D &location, const seen_t &moon,
                     const seen_t &sun, const seen_t &moonLater, const seen_t &sunLater, lunar_pair_t *pairs,
                     uint32_t *count, const uint32_t capacity) {
    const bool bodyIsSun = body == SOLAR_SUN;
    seen_t seen = sun;
    seen_t seenLater = sunLater;
    lunar_pair_t pair;
    lunar_distance_t later;

    const bool placed = bodyIsSun || (seen_from(body, julianDate, location, &seen) &&
                                      seen_from(body, julianDate + RATE_STEP / DAY_SECONDS, location, &seenLater));

    if (!placed || seen.altitude < LUNAR_PAIR_LOWEST) {
        return false;
    }

    pair.body = body;
    distance_between(moon, sun, seen, bodyIsSun, LUNAR_LIMB_BRIGHT, &pair.at);

    const bool good = pair.at.centreDistance >= LUNAR_PAIR_NEAREST && pair.at.centreDistance <= LUNAR_PAIR_FARTHEST &&
                      pair.at.hornMargin >= LUNAR_PAIR_HORN_MARGIN;

    if (!good) {
        return false;
    }

    distance_between(moonLater, sunLater, seenLater, bodyIsSun, pair.at.farLimb ? LUNAR_LIMB_FAR : LUNAR_LIMB_NEAR,
                     &later);
    pair.rate = (later.distance - pair.at.distance) / RATE_STEP;

    return fabs(pair.rate) >= LUNAR_SLOWEST_RATE && keep_fastest(pair, pairs, count, capacity);
}

uint32_t list_lunar_pairs(const double julianDate, const position_coords &position, lunar_pair_t *pairs,
                          const uint32_t capacity, const lunar_pairs_kept kept, void *context) {
    const unsigned long started = millis();
    const double later = julianDate + RATE_STEP / DAY_SECONDS;
    seen_t moon;
    seen_t sun;
    seen_t moonLater;
    seen_t sunLater;
    uint32_t count = 0;

    const bool seen = seen_from(SOLAR_MOON, julianDate, position.location, &moon) &&
                      seen_from(SOLAR_SUN, julianDate, position.location, &sun) &&
                      seen_from(SOLAR_MOON, later, position.location, &moonLater) &&
                      seen_from(SOLAR_SUN, later, position.location, &sunLater);

    if (!seen || moon.altitude < LUNAR_PAIR_LOWEST) {
        LOG_STATUS("Lunar pairs: the Moon is not up");
        return 0;
    }

    const uint32_t stars = starNames.countStars();
    const uint32_t solar = starNames.countSolarBodies();

    for (uint32_t n = 0; n < stars && n < STAR_BIT - 1; n++) {
        const bool better = try_pair(STAR((uint8_t) n), julianDate, position.location, moon, sun, moonLater, sunLater,
                                     pairs, &count, capacity);

        if (better && kept != nullptr) {
            kept(pairs, count, context);
        }
    }

    for (uint32_t n = 0; n < solar && n < SOLAR_BODY_COUNT; n++) {
        const uint8_t body = SOLAR((uint8_t) n);

        // The Earth-Moon barycentre and the Earth are for the calculations only
        if (!solar_used(body) || body == SOLAR_MOON) {
            continue;
        }

        const bool better = try_pair(body, julianDate, position.location, moon, sun, moonLater, sunLater, pairs,
                                     &count, capacity);

        if (better && kept != nullptr) {
            kept(pairs, count, context);
        }
    }

    LOG_STATUS("Lunar pairs: %lu good pairs, in %lu ms", (unsigned long) count, millis() - started);
    return count;
}
