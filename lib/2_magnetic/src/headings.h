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

// The variation at a place now, degrees, east positive; false where the place is not set, or the model gives none
bool variation_at(const position_p &place, double *variation);

// The variation as the chart's compass rose writes it, "1.3°E", the place's now, "none" when none is known; marked
// CAUTION or NO COMPASS near the magnetic poles (NOAA's zones), or "old model" beyond the model's span
void format_variation(char *text, size_t size, const position_p &place);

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
