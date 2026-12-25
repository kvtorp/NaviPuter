#include "headings.h"
#include "magnetic_model.h"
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

void format_variation(char *text, const size_t size, const position_p &place) {
    magnetic_field_t field;
    const bool known = place.provenance != NOT_SET && magneticModel.field(place.position, get_now(), &field);

    if (!known) {
        snprintf(text, size, "none");
        return;
    }

    // Rounded first, so that a variation of -0.04 is 0.0 and has no side
    const double tenths = round(field.variation * 10) / 10;
    const char *note = field.zone == COMPASS_BLACKOUT ? " NO COMPASS" : field.zone == COMPASS_CAUTION ? " CAUTION" :
                       field.beyondSpan ? " old model" : "";
    snprintf(text, size, "%.1f°%s%s", fabs(tenths), tenths > 0 ? "E" : tenths < 0 ? "W" : "", note);
}

heading_reference_t heading_reference() {
    return Persistence.getHeadingReference();
}

const char *heading_letter() {
    return heading_reference() == HEADING_MAGNETIC ? "M" : "";
}

void format_heading(char *text, const size_t size, const double trueDegrees, const position_p &from) {
    double variation = 0;
    const bool magnetic = heading_reference() == HEADING_MAGNETIC;
    const bool known = magnetic && isfinite(trueDegrees) && variation_at(from, &variation);
    char bearing[16];

    format_bearing(bearing, sizeof(bearing), known ? trueDegrees - variation : trueDegrees);
    snprintf(text, size, "%s%s", bearing, known ? "M" : magnetic && isfinite(trueDegrees) ? "T" : "");
}

void format_heading(char *text, const size_t size, const double trueDegrees, const position_coords &from) {
    position_p place;
    place.position = from;
    place.provenance = PROVIDED;
    format_heading(text, size, trueDegrees, place);
}

bool heading_variation(const position_p &from, double *variation) {
    *variation = 0;
    return heading_reference() == HEADING_MAGNETIC && variation_at(from, variation);
}

bool heading_to_true(const double typed, const position_p &from, double *trueDegrees) {
    if (heading_reference() != HEADING_MAGNETIC) {
        *trueDegrees = typed;
        return true;
    }

    double variation = 0;
    const bool known = variation_at(from, &variation);

    if (!known) {
        LOG_ERROR("ER1907", "A magnetic heading of %.1f: no variation at the place it is steered from", typed);
        return false;
    }

    *trueDegrees = fmod(fmod(typed + variation, 360) + 360, 360);
    return true;
}
