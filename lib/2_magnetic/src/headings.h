//
// Headings as the navigator chose to see and type them (info/magnetic.md): true inside, always; magnetic at the edges,
// by the variation of the place a heading is steered from, now. The almanac's and the sights' azimuths are never
// converted: they are what the navigator checks by hand.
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

// The navigator's choice, from the settings
heading_reference_t heading_reference();

// The letter of a heading in the navigator's choice: "" for true, "M" for magnetic
const char *heading_letter();

/*
 * A true heading as the navigator chose to see it: true "062.4°", magnetic by the variation at from "058.1°M". Where
 * the variation is not known there, the heading stays true and says so, "062.4°T"
 */
void format_heading(char *text, size_t size, double trueDegrees, const position_p &from);
void format_heading(char *text, size_t size, double trueDegrees, const position_coords &from);

// The variation headings are shown and typed by at from: true, with it, where they are magnetic and it is known there;
// false for true headings, or where it is not known, 0
bool heading_variation(const position_p &from, double *variation);

/*
 * A heading typed in the navigator's choice made true, by the variation at from: false when it is magnetic and the
 * variation is not known there
 */
bool heading_to_true(double typed, const position_p &from, double *trueDegrees);

#endif //NAVIPUTER_HEADINGS_H
