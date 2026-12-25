#include "headings.h"
#include "magnetic_model.h"
#include "deviation.h"
#include <angles.h>
#include <logging.h>
#include <persistence.h>
#include <device_clock.h>
#include <math.h>

bool variation_at(const position_p &place, double *variation) {
    if (place.provenance == NOT_SET) {
        return false;
    }

    magnetic_field_t field;
    const bool found = magneticModel.field(place.position, get_now(), &field);

    if (found) {
        *variation = field.variation;
    }

    return found;
}

// Rounded first, so that -0.04 is 0.0 and has no side
static void format_east_west(char *text, const size_t size, const double degrees, const char *note) {
    const double tenths = round(degrees * 10) / 10;
    snprintf(text, size, "%.1f°%s%s", fabs(tenths), tenths > 0 ? "E" : tenths < 0 ? "W" : "", note);
}

void format_variation(char *text, const size_t size, const position_p &place) {
    magnetic_field_t field;
    const bool known = place.provenance != NOT_SET && magneticModel.field(place.position, get_now(), &field);

    if (!known) {
        snprintf(text, size, "none");
        return;
    }

    const char *note = field.zone == COMPASS_BLACKOUT ? " NO COMPASS" : field.zone == COMPASS_CAUTION ? " CAUTION" :
                       field.beyondSpan ? " old model" : "";
    format_east_west(text, size, field.variation, note);
}

void format_deviation(char *text, const size_t size, const double deviation) {
    format_east_west(text, size, deviation, "");
}

heading_reference_t heading_reference() {
    return Persistence.getHeadingReference();
}

static double wrap(const double degrees) {
    return fmod(fmod(degrees, 360) + 360, 360);
}

// What converting at from takes: the variation, and the curve where compass headings are wanted and there is one
typedef struct heading_frame_t {
    char letter = 0;
    double variation = 0;
    deviation_curve_t curve = {};
} heading_frame_t;

static heading_frame_t frame_at(const position_p &from) {
    heading_frame_t frame;
    const heading_reference_t reference = heading_reference();

    if (reference == HEADING_TRUE) {
        return frame;
    }

    const bool varied = variation_at(from, &frame.variation);

    if (!varied) {
        frame.letter = 'T';
        return frame;
    }

    const bool curved = reference == HEADING_COMPASS && deviation_curve(&frame.curve);
    frame.letter = curved ? 'C' : 'M';
    return frame;
}

char heading_letter(const position_p &from) {
    return frame_at(from).letter;
}

static double shown_in(const heading_frame_t &frame, const double trueDegrees) {
    const double magnetic = wrap(trueDegrees - frame.variation);

    return frame.letter == 'C' ? compass_from_magnetic(frame.curve, magnetic) : magnetic;
}

double heading_shown(const double trueDegrees, const position_p &from) {
    return shown_in(frame_at(from), trueDegrees);
}

double heading_typed(const double typed, const position_p &from) {
    const heading_frame_t frame = frame_at(from);
    const double magnetic = frame.letter == 'C' ? typed + curve_deviation(frame.curve, typed) : typed;

    return wrap(magnetic + frame.variation);
}

void format_heading_in(char *text, const size_t size, const double degrees, const char letter) {
    char bearing[16];
    format_bearing(bearing, sizeof(bearing), degrees);

    if (letter == 0) {
        snprintf(text, size, "%s", bearing);
        return;
    }

    snprintf(text, size, "%s%c", bearing, letter);
}

void format_heading(char *text, const size_t size, const double trueDegrees, const position_p &from) {
    if (!isfinite(trueDegrees)) {
        format_bearing(text, size, trueDegrees);
        return;
    }

    const heading_frame_t frame = frame_at(from);
    format_heading_in(text, size, shown_in(frame, trueDegrees), frame.letter);
}

void format_heading(char *text, const size_t size, const double trueDegrees, const position_coords &from) {
    position_p place;
    place.position = from;
    place.provenance = PROVIDED;
    format_heading(text, size, trueDegrees, place);
}
