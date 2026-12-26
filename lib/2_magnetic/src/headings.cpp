#include "headings.h"
#include "magnetic_model.h"
#include "deviation.h"
#include <angles.h>
#include <geodesy.h>
#include <logging.h>
#include <persistence.h>
#include <device_clock.h>
#include <math.h>

double own_variation_in(const own_variation_t &own, const double year) {
    return own.variation + own.annualChange * (year - own.year);
}

// The own variation holds at the place: set, and within its radius
static bool own_holds(const own_variation_t &own, const position_coords &place) {
    if (!own.set) {
        return false;
    }

    const position_coords charted = position_at_lat_lon(own.latitude, own.longitude);
    const position_coords at = position_at_lat_lon(place.latitude, place.longitude);

    return great_circle_nm(charted.location, at.location) <= own.radius;
}

bool variation_found(const position_coords &place, const timepoint_t &time, variation_t *variation) {
    const own_variation_t own = Persistence.getOwnVariation();
    magnetic_field_t field;
    const bool modelled = magneticModel.field(place, time, &field);

    *variation = variation_t();
    variation->noCompass = modelled && field.zone == COMPASS_BLACKOUT;
    variation->caution = modelled && field.zone == COMPASS_CAUTION;

    if (!own_holds(own, place)) {
        variation->degrees = field.variation;
        variation->oldModel = field.beyondSpan;
        return modelled;
    }

    const double year = decimal_year(time);

    if (fabs(year - own.year) > OWN_VARIATION_YEARS) {
        LOG_STATUS("Own variation of %.0f not carried to %.1f", own.year, year);
        return false;
    }

    variation->degrees = own_variation_in(own, year);
    variation->own = true;
    return true;
}

bool variation_at(const position_p &place, double *variation) {
    variation_t found;
    const bool known = place.provenance != NOT_SET && variation_found(place.position, get_now(), &found);

    if (known) {
        *variation = found.degrees;
    }

    return known;
}

// Rounded first, so that -0.04 is 0.0 and has no side
static void format_east_west(char *text, const size_t size, const double degrees, const char *note) {
    const double tenths = round(degrees * 10) / 10;
    snprintf(text, size, "%.1f°%s%s", fabs(tenths), tenths > 0 ? "E" : tenths < 0 ? "W" : "", note);
}

void format_variation(char *text, const size_t size, const variation_t &variation) {
    const char *note = variation.noCompass ? " NO COMPASS" : variation.caution ? " CAUTION" :
                       variation.own ? " own" : variation.oldModel ? " old model" : "";
    format_east_west(text, size, variation.degrees, note);
}

void format_variation(char *text, const size_t size, const position_p &place) {
    variation_t variation;
    const bool known = place.provenance != NOT_SET && variation_found(place.position, get_now(), &variation);

    if (!known) {
        snprintf(text, size, "none");
        return;
    }

    format_variation(text, size, variation);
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
