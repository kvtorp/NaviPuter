//
// The background of the sky: directions among the stars as seen from a place and time, and the asterisms traced in
// them (observation_plan.h). Floats: it is drawn again with every key, and well under a degree is enough
//

#include "observation_plan.h"
#include "stars_calc.h"
#include "asterisms_data.h"
#include <erfa.h>
#include <math.h>

static constexpr float DEGREE = (float) (M_PI / 180);

bool make_sky_orientation(const plan_situation_t &situation, sky_orientation_t *frame) {
    if (!situation.known) {
        return false;
    }

    timepoint_t time = situation.time;
    compute_julian_date(&time);

    /*
     * Mean sidereal time, in double once, the rest in floats: the Earth rotation angle and the precession in right
     * ascension since J2000, the first two terms of IAU 2006's polynomial as eraGmst06 has it; the rest stays under
     * 0.01" for a century. In radians: 4612.156534" a Julian century of TT
     */
    const double earthRotation = eraEra00(time.julianDay, time.julianDateFraction + TIME_UT1_UTC_DIFFERENCE);
    const double centuries = ((double) time.julianDay - 2451545.0 + time.julianDateFraction +
                              TIME_TT_UTC_DIFFERENCE_JD) / 36525.0;
    const double meanSidereal = earthRotation + (0.014506 + 4612.156534 * centuries) * M_PI / (180.0 * 3600.0);
    const double localSidereal = meanSidereal + situation.position.longitude * M_PI / 180;
    const float latitude = (float) situation.position.latitude * DEGREE;

    frame->sinLatitude = sinf(latitude);
    frame->cosLatitude = cosf(latitude);
    frame->sinSidereal = (float) sin(localSidereal);
    frame->cosSidereal = (float) cos(localSidereal);
    return true;
}

// A unit vector, x towards the equinox, z towards the pole
static void unit_of(const float rightAscension, const float declination, float v[3]) {
    const float cosDeclination = cosf(declination * DEGREE);
    v[0] = cosDeclination * cosf(rightAscension * DEGREE);
    v[1] = cosDeclination * sinf(rightAscension * DEGREE);
    v[2] = sinf(declination * DEGREE);
}

/*
 * A unit vector turned to the meridian: x' cos(declination) cos(hour angle), y' -cos(declination) sin(hour angle),
 * eastwards; then up, north and east at the place, and from them the altitude and the azimuth from north through east
 */
static void horizon_of(const sky_orientation_t &frame, const float v[3], float *altitude, float *azimuth) {
    const float meridian = frame.cosSidereal * v[0] + frame.sinSidereal * v[1];
    const float east = -frame.sinSidereal * v[0] + frame.cosSidereal * v[1];
    const float up = frame.cosLatitude * meridian + frame.sinLatitude * v[2];
    const float north = frame.cosLatitude * v[2] - frame.sinLatitude * meridian;
    const float clamped = up > 1 ? 1 : up < -1 ? -1 : up;

    *altitude = asinf(clamped);
    const float bearing = atan2f(east, north);
    *azimuth = bearing < 0 ? bearing + 2 * (float) M_PI : bearing;
}

void sky_direction(const sky_orientation_t &frame, const float rightAscension, const float declination, float *altitude,
                   float *azimuth) {
    float v[3];
    unit_of(rightAscension, declination, v);
    horizon_of(frame, v, altitude, azimuth);
}

// The point a part t of the way from a to b, along the great circle: between them, normalised
static void between(const float a[3], const float b[3], const float t, float v[3]) {
    for (int axis = 0; axis < 3; axis++) {
        v[axis] = a[axis] + (b[axis] - a[axis]) * t;
    }

    const float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    for (int axis = 0; axis < 3; axis++) {
        v[axis] /= length;
    }
}

void trace_asterisms(const plan_situation_t &situation, const sky_piece_t piece, void *context) {
    sky_orientation_t frame;

    if (!make_sky_orientation(situation, &frame)) {
        return;
    }

    for (uint16_t line = 0; line < ASTERISM_LINE_COUNT; line++) {
        float from[3];
        float to[3];
        unit_of(ASTERISM_STARS[ASTERISM_LINES[line][0]][0], ASTERISM_STARS[ASTERISM_LINES[line][0]][1], from);
        unit_of(ASTERISM_STARS[ASTERISM_LINES[line][1]][0], ASTERISM_STARS[ASTERISM_LINES[line][1]][1], to);

        const float dot = from[0] * to[0] + from[1] * to[1] + from[2] * to[2];
        const float angle = acosf(dot > 1 ? 1 : dot < -1 ? -1 : dot) / DEGREE;
        const int pieces = angle > ASTERISM_PIECE ? (int) ceilf(angle / ASTERISM_PIECE) : 1;

        float altitude = 0;
        float azimuth = 0;
        horizon_of(frame, from, &altitude, &azimuth);

        for (int n = 1; n <= pieces; n++) {
            float point[3];
            between(from, to, (float) n / (float) pieces, point);

            float nextAltitude = 0;
            float nextAzimuth = 0;
            horizon_of(frame, point, &nextAltitude, &nextAzimuth);

            if (altitude >= 0 && nextAltitude >= 0) {
                piece(altitude, azimuth, nextAltitude, nextAzimuth, context);
            }

            altitude = nextAltitude;
            azimuth = nextAzimuth;
        }
    }
}

void trace_asterism_lines(const star_piece_t piece, void *context) {
    for (uint16_t line = 0; line < ASTERISM_LINE_COUNT; line++) {
        float from[3];
        float to[3];
        unit_of(ASTERISM_STARS[ASTERISM_LINES[line][0]][0], ASTERISM_STARS[ASTERISM_LINES[line][0]][1], from);
        unit_of(ASTERISM_STARS[ASTERISM_LINES[line][1]][0], ASTERISM_STARS[ASTERISM_LINES[line][1]][1], to);

        const float dot = from[0] * to[0] + from[1] * to[1] + from[2] * to[2];
        const float angle = acosf(dot > 1 ? 1 : dot < -1 ? -1 : dot) / DEGREE;
        const int pieces = angle > ASTERISM_PIECE ? (int) ceilf(angle / ASTERISM_PIECE) : 1;
        float start[3] = { from[0], from[1], from[2] };

        for (int n = 1; n <= pieces; n++) {
            float point[3];
            between(from, to, (float) n / (float) pieces, point);
            piece(start, point, context);

            for (int axis = 0; axis < 3; axis++) {
                start[axis] = point[axis];
            }
        }
    }
}
