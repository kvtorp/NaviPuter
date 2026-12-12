#include "day_almanac.h"
#include "stars_calc.h"
#include "stars_horizon.h"
#include "ephemeris_files.h"
#include <logging.h>
#include <vector.h>

static constexpr int32_t DAY_SECONDS = 86400;

/*
 * The altitude is sampled every 20 minutes through the day, and each crossing found between two samples is narrowed
 * down to the second. Two crossings of one level closer together than that are missed: a body that grazes the horizon,
 * which happens near the poles only.
 *
 * The day is the apparent solar day, from the Sun's passage below the pole to the next: within the equation of time,
 * at most 16.5 minutes, of the mean midnights. The samples reach a step beyond these on both sides
 */
static constexpr int32_t SAMPLE_STEP = 1200;
static constexpr int32_t MARGIN = SAMPLE_STEP;
static constexpr int32_t SAMPLES = (DAY_SECONDS + 2 * MARGIN) / SAMPLE_STEP + 1;

static constexpr double DEGREE = M_PI / 180;
static constexpr double TWILIGHT_DEPTH[TWILIGHTS] = { 6 * DEGREE, 12 * DEGREE, 18 * DEGREE };

// Of the ecliptic to the equator: the Moon east or west of the Sun along the ecliptic, and so waxing or waning. Any
// value of this century tells the sides apart, which are only in doubt right at new and full moon
static constexpr double OBLIQUITY = 23.44 * DEGREE;


// Where a body is at one second of the day, as far as the events need it
typedef struct day_point_t {
    double altitude = 0;        // Geometric, of the centre, from the observer
    double azimuth = 0;         // NAN at a pole
    double radius = 0;          // The angular radius, from the observer
} day_point_t;

// And where it is seen, at an event
typedef struct day_sample_t {
    day_point_t point;
    horizon_position_t horizon;
} day_sample_t;

// One body through the day at one place: seconds from start, the first sample; its events looked for from to to
typedef struct day_body_t {
    uint8_t body;
    double start;
    Vector3D location;
    double heightOfEye;
    int32_t from;
    int32_t to;
} day_body_t;

// What the events measure: zero at the event
typedef enum { LIMB_ON_HORIZON, CENTRE_BELOW, ON_MERIDIAN } day_measure_t;

// One body's day, sampled: kept out of the stack. Every event of the body is found in the same samples
static day_point_t sampled[SAMPLES];

// The almanacs computed for the day, for the log: what the day costs
static uint32_t almanacsComputed = 0;


static bool sample_at(const day_body_t &body, const int32_t second, day_sample_t *sample) {
    almanacsComputed++;
    almanac_t almanac;
    step0_set_time_body(&almanac, time_at(body.start + (double) second / DAY_SECONDS), body.body, { 0, 0, 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0469", "Day almanac: body %u not found at second %ld of the day", body.body, (long) second);
        return false;
    }

    const bool placed = compute_horizon_position(&almanac, body.location, body.heightOfEye, &sample->horizon);

    if (!placed) {
        LOG_ERROR("ER0470", "Day almanac: body %u not placed at second %ld of the day", body.body, (long) second);
        return false;
    }

    sample->point.altitude = sample->horizon.geometricAltitude;
    sample->point.azimuth = sample->horizon.azimuth;
    sample->point.radius = almanac.step8.angularRadius;
    return true;
}

/*
 * The upper limb on the horizon: the centre below it by the radius and the refraction there. The meridian: sin of the
 * azimuth, east positive, passes zero going down at the meridian passage (and up at the one below the pole)
 */
static double measure(const day_point_t &point, const day_measure_t what, const double depth) {
    switch (what) {
        case LIMB_ON_HORIZON:
            return point.altitude + point.radius + refraction_at_apparent_altitude(0);
        case CENTRE_BELOW:
            return point.altitude + depth;
        case ON_MERIDIAN:
            return sin(point.azimuth);
    }

    return NAN;
}

static bool sample_day(const day_body_t &body) {
    for (int32_t i = 0; i < SAMPLES; i++) {
        day_sample_t sample;
        const bool found = sample_at(body, i * SAMPLE_STEP, &sample);

        if (!found) {
            return false;
        }

        sampled[i] = sample.point;
    }

    return true;
}

/*
 * Between two samples, the second at which the measure comes to the side of the later one, and the body there. By
 * false position: the next guess where the straight line between the two ends crosses zero. The Illinois variant halves
 * the value of an end that stays twice running, so that the bracket closes from both sides. A handful of almanacs, where
 * halving the bracket to the second takes eleven
 */
static bool narrow(const day_body_t &body, const day_measure_t what, const double depth, const int32_t sample,
                   int32_t *second, day_sample_t *at) {
    int32_t before = sample * SAMPLE_STEP;
    int32_t after = before + SAMPLE_STEP;
    double valueBefore = measure(sampled[sample], what, depth);
    double valueAfter = measure(sampled[sample + 1], what, depth);
    const bool afterAbove = valueAfter >= 0;
    enum { NEITHER, BEFORE, AFTER } stayed = NEITHER;

    while (after - before > 1) {
        const double fraction = valueBefore / (valueBefore - valueAfter);
        const int32_t guess = before + (int32_t) lround(fraction * (after - before));
        const int32_t middle = guess <= before ? before + 1 : guess >= after ? after - 1 : guess;

        day_sample_t probe;
        const bool found = sample_at(body, middle, &probe);

        if (!found) {
            return false;
        }

        const double value = measure(probe.point, what, depth);
        const bool onAfterSide = (value >= 0) == afterAbove;

        if (onAfterSide) {
            after = middle;
            valueAfter = value;
            valueBefore = stayed == BEFORE ? valueBefore / 2 : valueBefore;
            stayed = BEFORE;
        } else {
            before = middle;
            valueBefore = value;
            valueAfter = stayed == AFTER ? valueAfter / 2 : valueAfter;
            stayed = AFTER;
        }
    }

    *second = after;
    return sample_at(body, after, at);
}

// The first crossing of the measure, upwards or downwards, from the body's from to its to; without one, which side it
// keeps to
static bool find_event(const day_body_t &body, const day_measure_t what, const double depth, const bool upwards,
                       day_event_t *event) {
    *event = day_event_t();
    bool above = true;
    bool below = true;

    for (int32_t i = 0; i < SAMPLES; i++) {
        const bool inside = i * SAMPLE_STEP >= body.from && i * SAMPLE_STEP <= body.to;
        const double value = measure(sampled[i], what, depth);
        above = above && (!inside || value >= 0);
        below = below && (!inside || value < 0);
    }

    event->state = above ? day_event_t::ABOVE : below ? day_event_t::BELOW : day_event_t::NONE;

    for (int32_t i = 0; i + 1 < SAMPLES; i++) {
        const double value = measure(sampled[i], what, depth);
        const double next = measure(sampled[i + 1], what, depth);
        const bool crossesUp = value < 0 && next >= 0;
        const bool crossesDown = value >= 0 && next < 0;
        const bool overlaps = (i + 1) * SAMPLE_STEP > body.from && i * SAMPLE_STEP < body.to;

        if (!overlaps || (upwards ? !crossesUp : !crossesDown)) {
            continue;
        }

        day_sample_t at;
        int32_t second = 0;
        const bool narrowed = narrow(body, what, depth, i, &second, &at);

        if (!narrowed) {
            return false;
        }

        // In the bracket, but before the day begins or after it ends: the other day's
        if (second < body.from || second >= body.to) {
            continue;
        }

        event->state = day_event_t::FOUND;
        event->julianDate = body.start + (double) second / DAY_SECONDS;
        event->azimuth = at.point.azimuth;
        event->altitude = at.horizon.observable ? at.horizon.sextantAltitude : NAN;
        return true;
    }

    return true;
}

// The events of one body, sampled: rising, meridian passage, setting
static bool body_events(const day_body_t &body, day_event_t *rise, day_event_t *noon, day_event_t *set) {
    const bool risen = find_event(body, LIMB_ON_HORIZON, 0, true, rise);
    const bool gone = risen && find_event(body, LIMB_ON_HORIZON, 0, false, set);

    return gone && find_event(body, ON_MERIDIAN, 0, false, noon);
}

// The geocentric position of the Sun or the Moon, km, ICRS, light-time corrected
static bool geocentric(const uint8_t body, const double julianDate, Vector3D *position, Vector3D *pole) {
    almanac_t almanac;
    step0_set_time_body(&almanac, time_at(julianDate), body, { 0, 0, 0 });

    for (int i = 0; i < calculate_sky_position.length && almanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&almanac);
    }

    if (almanac.state != almanac_t::COMPLETE) {
        LOG_ERROR("ER0471", "Day almanac: no geocentric position of body %u for the phase", body);
        return false;
    }

    *position = almanac.step5.position - almanac.step1.earthPosition;
    // The ecliptic's pole of date: tilted from the celestial pole by the obliquity, away from the summer solstice
    *pole = cos(OBLIQUITY) * almanac.step0.celestialPoleZAxis - sin(OBLIQUITY) * almanac.step0.equatorYAxis;
    return true;
}

/*
 * The phase angle, at the Moon between the Sun and the Earth, gives the part lit: (1 + cos i) / 2. Waxing when the
 * Moon is east of the Sun, counterclockwise from it around the ecliptic's pole
 */
static bool moon_phase(const double julianDate, double *lit, bool *waxing) {
    Vector3D moon = {};
    Vector3D sun = {};
    Vector3D pole = {};
    const bool moonFound = geocentric(SOLAR_MOON, julianDate, &moon, &pole);
    const bool sunFound = moonFound && geocentric(SOLAR_SUN, julianDate, &sun, &pole);

    if (!sunFound) {
        return false;
    }

    const Vector3D toSun = sun - moon;
    const Vector3D toEarth = moon * -1.0;
    const double cosPhase = dot(toSun, toEarth) / (norm(toSun) * norm(toEarth));

    *lit = (1 + cosPhase) / 2;
    *waxing = dot(cross(sun, moon), pole) > 0;
    return true;
}


// The events of the Sun, the twilights, and the events of the Moon
static bool wrapComputeDay(day_body_t sun, day_body_t moon, day_almanac_t *almanac) {
    const bool sunSampled = sample_day(sun);

    if (!sunSampled) {
        LOG_ERROR("ER0476", "Day almanac: the Sun could not be sampled");
        return false;
    }

    // The day: from the Sun's passage below the pole near the first mean midnight, to the next. Without the Sun's
    // azimuth, at a pole, the mean day
    day_event_t begins;
    day_event_t ends;
    const bool begun = find_event(sun, ON_MERIDIAN, 0, true, &begins);
    sun.from = begins.state == day_event_t::FOUND ? (int32_t) lround((begins.julianDate - sun.start) * DAY_SECONDS) + 1
               : MARGIN;
    const bool ended = begun && find_event(sun, ON_MERIDIAN, 0, true, &ends);

    if (!ended) {
        LOG_ERROR("ER0477", "Day almanac: the Sun's passage below the pole could not be found");
        return false;
    }

    sun.from = begins.state == day_event_t::FOUND ? sun.from - 1 : MARGIN;
    sun.to = ends.state == day_event_t::FOUND ? (int32_t) lround((ends.julianDate - sun.start) * DAY_SECONDS)
             : MARGIN + DAY_SECONDS;
    moon.from = sun.from;
    moon.to = sun.to;
    almanac->start = sun.start + (double) sun.from / DAY_SECONDS;
    almanac->end = sun.start + (double) sun.to / DAY_SECONDS;

    const bool sunDone = body_events(sun, &almanac->sunRise, &almanac->sunNoon, &almanac->sunSet);

    if (!sunDone) {
        LOG_ERROR("ER0472", "Day almanac: the Sun's day could not be computed");
        return false;
    }

    // At the start: up, or as many twilights deep as the Sun's centre is not below
    day_sample_t sunAtStart;
    const bool sunPlaced = sample_at(sun, sun.from, &sunAtStart);

    if (!sunPlaced) {
        return false;
    }

    almanac->lightAtStart = SUN_NIGHT;

    for (uint8_t i = TWILIGHTS; i > 0; i--) {
        const bool above = measure(sunAtStart.point, CENTRE_BELOW, TWILIGHT_DEPTH[i - 1]) >= 0;
        almanac->lightAtStart = above ? (sun_light_t) (SUN_NIGHT + TWILIGHTS + 1 - i) : almanac->lightAtStart;
    }

    almanac->lightAtStart = measure(sunAtStart.point, LIMB_ON_HORIZON, 0) >= 0 ? SUN_DAY : almanac->lightAtStart;

    for (uint8_t i = 0; i < TWILIGHTS; i++) {
        const bool dawned = find_event(sun, CENTRE_BELOW, TWILIGHT_DEPTH[i], true, &almanac->dawn[i]);
        const bool dusked = dawned && find_event(sun, CENTRE_BELOW, TWILIGHT_DEPTH[i], false, &almanac->dusk[i]);

        if (!dusked) {
            LOG_ERROR("ER0473", "Day almanac: twilight %u could not be computed", i);
            return false;
        }
    }

    const bool moonSampled = sample_day(moon);
    const bool moonDone = moonSampled && body_events(moon, &almanac->moonRise, &almanac->moonNoon, &almanac->moonSet);

    if (!moonDone) {
        LOG_ERROR("ER0474", "Day almanac: the Moon's day could not be computed");
        return false;
    }

    day_sample_t moonAtStart;
    const bool moonPlaced = sample_at(moon, moon.from, &moonAtStart);
    almanac->moonUpAtStart = moonPlaced && measure(moonAtStart.point, LIMB_ON_HORIZON, 0) >= 0;

    return moonPlaced;
}


bool compute_day_almanac(const uint32_t year, const uint32_t month, const uint32_t day, const position_coords &place,
                         const double heightOfEye, day_almanac_t *almanac) {
    *almanac = day_almanac_t();

    // The date's Julian day number begins at its noon; its midnight is half a day before. Moved by the longitude, to
    // the whole second, so that the times of the day are whole seconds: the mean midnight. The samples begin a margin
    // before it
    const double midnight = julian_day_number(year, month, day) - 0.5;
    const double shift = round(-place.longitude / 360 * DAY_SECONDS) / DAY_SECONDS;
    const double first = midnight + shift - (double) MARGIN / DAY_SECONDS;

    const day_body_t sun = { .body = SOLAR_SUN, .start = first, .location = place.location,
                             .heightOfEye = heightOfEye, .from = 0, .to = (SAMPLES - 1) * SAMPLE_STEP };
    day_body_t moon = sun;
    moon.body = SOLAR_MOON;

    almanacsComputed = 0;
    // For the day: the planet file stays open through every almanac, and the Earth's precession and nutation are
    // those of the mean noon, less than 0.1" from those of any instant of the day: a hundredth of a second of time
    solarSystemEphemeris.begin();
    hold_earth_orientation(time_at(midnight + shift + 0.5));
    const bool done = wrapComputeDay(sun, moon, almanac);
    release_earth_orientation();
    solarSystemEphemeris.end();

    if (!done) {
        return false;
    }

    const bool phased = moon_phase((almanac->start + almanac->end) / 2, &almanac->moonLit, &almanac->moonWaxing);

    if (!phased) {
        LOG_ERROR("ER0475", "Day almanac: the Moon's phase could not be computed");
        return false;
    }

    LOG_STATUS("Day almanac from JD %.5f: Moon %.0f%% lit, %s; %lu almanacs", almanac->start, almanac->moonLit * 100,
               almanac->moonWaxing ? "waxing" : "waning", (unsigned long) almanacsComputed);
    return true;
}


static constexpr int8_t SAME = -1;

// The calendar while it is made: each entry with the light it brings and the Moon up (1) or down (0), or SAME
typedef struct day_draft_t {
    day_entry_t entries[DAY_ENTRIES];
    int8_t lights[DAY_ENTRIES];
    int8_t moons[DAY_ENTRIES];
    uint8_t count;
} day_draft_t;

// One entry, kept in the order of time as they come: the later ones move up one, an equal time stays before it
static void add_entry(day_draft_t *draft, const decltype(day_entry_t::what) what, const double julianDate,
                      const day_event_t *event, const int8_t light, const int8_t moonUp) {
    if (draft->count >= DAY_ENTRIES) {
        return;
    }

    uint8_t at = draft->count;

    while (at > 0 && draft->entries[at - 1].julianDate > julianDate) {
        draft->entries[at] = draft->entries[at - 1];
        draft->lights[at] = draft->lights[at - 1];
        draft->moons[at] = draft->moons[at - 1];
        at--;
    }

    draft->entries[at] = day_entry_t();
    draft->entries[at].what = what;
    draft->entries[at].julianDate = julianDate;
    draft->entries[at].event = event;
    draft->lights[at] = light;
    draft->moons[at] = moonUp;
    draft->count++;
}

// An event found: the event, if it is one, then the state it brings, if any
static void add_event(day_draft_t *draft, const day_event_t &event, const decltype(day_entry_t::what) what,
                      const int8_t light, const int8_t moonUp) {
    if (event.state != day_event_t::FOUND) {
        return;
    }

    if (what != day_entry_t::LIGHT) {
        add_entry(draft, what, event.julianDate, &event, SAME, moonUp);
    }

    if (light != SAME) {
        add_entry(draft, day_entry_t::LIGHT, event.julianDate, nullptr, light, SAME);
    }
}

uint8_t day_calendar(const day_almanac_t &almanac, day_entry_t entries[DAY_ENTRIES]) {
    static day_draft_t draft;
    draft.count = 0;

    add_entry(&draft, day_entry_t::MIDNIGHT, almanac.start, nullptr, SAME, SAME);
    add_entry(&draft, day_entry_t::LIGHT, almanac.start, nullptr, almanac.lightAtStart, SAME);

    // The morning's twilight i brings its own light, the evening's end of it the next darker one. The astronomical
    // twilight's begin and end are dawn and dusk; the others pass without an event
    for (uint8_t i = 0; i < TWILIGHTS; i++) {
        const int8_t own = (int8_t) (SUN_CIVIL - i);
        const bool astronomical = i == TWILIGHTS - 1;
        add_event(&draft, almanac.dawn[i], astronomical ? day_entry_t::DAWN : day_entry_t::LIGHT, own, SAME);
        add_event(&draft, almanac.dusk[i], astronomical ? day_entry_t::DUSK : day_entry_t::LIGHT, (int8_t) (own - 1),
                  SAME);
    }

    add_event(&draft, almanac.sunRise, day_entry_t::SUNRISE, SUN_DAY, SAME);
    add_event(&draft, almanac.sunNoon, day_entry_t::SUN_NOON, SAME, SAME);
    add_event(&draft, almanac.sunSet, day_entry_t::SUNSET, SUN_CIVIL, SAME);
    add_event(&draft, almanac.moonRise, day_entry_t::MOONRISE, SAME, 1);
    add_event(&draft, almanac.moonNoon, day_entry_t::MOON_NOON, SAME, SAME);
    add_event(&draft, almanac.moonSet, day_entry_t::MOONSET, SAME, 0);
    add_entry(&draft, day_entry_t::MIDNIGHT, almanac.end, nullptr, SAME, SAME);

    // The states carried on from the start
    sun_light_t light = almanac.lightAtStart;
    bool moonUp = almanac.moonUpAtStart;

    for (uint8_t i = 0; i < draft.count; i++) {
        light = draft.lights[i] != SAME ? (sun_light_t) draft.lights[i] : light;
        moonUp = draft.moons[i] != SAME ? draft.moons[i] == 1 : moonUp;
        entries[i] = draft.entries[i];
        entries[i].light = light;
        entries[i].moonUp = moonUp;
    }

    return draft.count;
}
