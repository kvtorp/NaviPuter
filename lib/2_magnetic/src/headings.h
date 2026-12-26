//
// Headings as the navigator chose to see and type them (info/magnetic.md): true inside, always; magnetic or compass at
// the edges, by the variation of the place a heading is steered from, now, and the deviation curve. The almanac's and
// the sights' azimuths are never converted: they are what the navigator checks by hand.
//

#ifndef NAVIPUTER_HEADINGS_H
#define NAVIPUTER_HEADINGS_H
#include <basic_types.h>
#include <persistence_types.h>
#include <stddef.h>

// The variation at a place and time, and where it came from
typedef struct variation_t {
    double degrees = 0;         // east positive
    bool own = false;           // the navigator's own, from the chart, not the model's
    bool noCompass = false;     // NOAA's zones near the magnetic poles, by the model, where it gives a field
    bool caution = false;
    bool oldModel = false;      // the model's, the date beyond its span
} variation_t;

// A year further than this from the rose's, the own variation is no longer carried: as for the time not set
constexpr double OWN_VARIATION_YEARS = 100;

/*
 * The variation at a place and time: the navigator's own where it holds, within its radius of its place (todo 3.4),
 * carried from the rose's year by the annual change; the model's elsewhere. False where neither gives one: no model,
 * a pole, or a date too far from either
 */
bool variation_found(const position_coords &place, const timepoint_t &time, variation_t *variation);

// The own variation carried to a decimal year, degrees, east positive
double own_variation_in(const own_variation_t &own, double year);

// The variation at a place now, degrees, east positive; false where the place is not set, or none is known
bool variation_at(const position_p &place, double *variation);

// The variation as the chart's compass rose writes it, "1.3°E", the place's now, "none" when none is known; marked
// "own" where it is the navigator's, CAUTION or NO COMPASS near the magnetic poles (NOAA's zones), or "old model"
// beyond the model's span
void format_variation(char *text, size_t size, const position_p &place);
void format_variation(char *text, size_t size, const variation_t &variation);

// A deviation as a deviation card writes it, "2.1°E", "0.0°"
void format_deviation(char *text, size_t size, double deviation);

// The navigator's choice, from the settings
heading_reference_t heading_reference();

/*
 * The letter headings steered from from are shown and typed in: 0 for true as the navigator chose, 'M' magnetic, 'C'
 * compass. Short of what is needed, the next best: compass without a deviation curve is magnetic, marked 'M'; magnetic
 * without a variation there is true, marked 'T'
 */
char heading_letter(const position_p &from);

// A true heading in the letter headings at from are shown in, degrees
double heading_shown(double trueDegrees, const position_p &from);

// A heading typed in that letter made true, degrees
double heading_typed(double typed, const position_p &from);

// A true heading as the navigator chose to see it: "062.4°", "058.1°M", "056.0°C", or "062.4°T" short of a variation
void format_heading(char *text, size_t size, double trueDegrees, const position_p &from);
void format_heading(char *text, size_t size, double trueDegrees, const position_coords &from);

// A heading already in the letter, with it: "058.1°M"
void format_heading_in(char *text, size_t size, double degrees, char letter);

#endif //NAVIPUTER_HEADINGS_H
