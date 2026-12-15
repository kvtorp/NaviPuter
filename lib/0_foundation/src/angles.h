//
// Angles: degrees and radians, and the text of an angle
//

#ifndef NAVIPUTER_ANGLES_H
#define NAVIPUTER_ANGLES_H

#include <stddef.h>
#include <basic_types.h>

double rad2deg(double rads);
double deg2rad(double degs);

// The right ascension and declination of a direction, ICRS or of date: hours in [0, 24), degrees in [-90, 90]
void right_ascension_declination(const Vector3D &direction, double *hours, double *degrees);

// An angle as text, rounded to a hundredth of a second: hours as 5h 14m 32.27s, degrees as -8° 12' 05.90".
// NAN as undefined
void format_hms(char *text, size_t size, double hours);
void format_dms(char *text, size_t size, double degrees);

// The angles a navigator reads, by the instrument they are for. Degrees and minutes to a tenth, as a sextant and the
// chart's scales take them: 23°26.2', -0°12.5'; hours the same way, 5h 14.5m. A bearing to a tenth of a degree, as a
// compass takes it and an azimuth is plotted: 062.4°, in [000.0, 360.0). NAN as undefined
void format_dm(char *text, size_t size, double degrees);
void format_hm(char *text, size_t size, double hours);
void format_bearing(char *text, size_t size, double degrees);

#endif //NAVIPUTER_ANGLES_H
