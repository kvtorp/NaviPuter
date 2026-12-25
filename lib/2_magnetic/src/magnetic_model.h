//
// The Earth's magnetic field from the World Magnetic Model, magnetic.bin, made by NaviMeris (NaviFication
// formats/magnetic_model.toml): for the magnetic variation of a place, and how far a compass can be trusted there
// (info/magnetic.md). The equations are the model's own, as NaviFication's navification/models/wmm.py runs them, which
// the pipeline checks the file with.
//

#ifndef NAVIPUTER_MAGNETIC_MODEL_H
#define NAVIPUTER_MAGNETIC_MODEL_H
#include <basic_types.h>
#include <file_formats.h>
#include <data_files.h>

typedef MagneticModelHeaderLayout MagneticModelHeader;
typedef MagneticModelRecordLayout MagneticCoefficient;

// How many records the model holds, by its header: what a copy's length is checked against
uint32_t magnetic_model_records(const MagneticModelHeader &header);

// The highest degree the device runs: the World Magnetic Model's. A model of a higher degree is refused
constexpr uint8_t MAGNETIC_MOST_DEGREE = 12;

// How far a compass can be trusted, by the horizontal field (NOAA's zones, decisions/magnetic.toml)
typedef enum : uint8_t {
    COMPASS_SOUND = 0,
    COMPASS_CAUTION = 1,        // the horizontal field below MAGNETIC_CAUTION_H: with care
    COMPASS_BLACKOUT = 2        // below MAGNETIC_BLACKOUT_H: not at all
} compass_zone_t;

typedef struct magnetic_field_t {
    double north = 0;           // nT, the field X, Y, Z
    double east = 0;
    double down = 0;
    double horizontal = 0;      // nT
    double variation = 0;       // degrees, east positive: the declination
    double year = 0;            // decimal year, the date it is for
    double epoch = 0;           // decimal years, the model's span
    double validUntil = 0;
    bool beyondSpan = false;    // the date outside the model's span: extrapolated, still given
    compass_zone_t zone = COMPASS_SOUND;
    file_text_12 model = {};    // "WMM-2025"
} magnetic_field_t;

// The decimal year of a time, as the model counts it: the year, and the part of it gone
double decimal_year(const timepoint_t &time);

class MagneticModel {
public:
    MagneticModel();

    /*
     * The field at a geodetic latitude and longitude (degrees), a height above the ellipsoid (km) and a decimal year,
     * every coefficient from one copy. False when no copy holds the model sound, at a pole, where the north is no
     * direction, or for a date more than the model's span beyond it, as when the time is not set. Within that, beyond
     * the span, it is given and marked beyondSpan.
     */
    bool field(double latitude, double longitude, double heightKm, double year, magnetic_field_t *result);

    // At sea level, at a place and time
    bool field(const position_coords &position, const timepoint_t &time, magnetic_field_t *result);

    // The model's name and span, from the first copy that checks out; false if none does
    bool span(file_text_12 *model, double *epoch, double *validUntil);

    /*
     * A newer model takes the place of an older one (info/magnetic.md): a copy whose header is sound and whose epoch
     * is earlier than that of a copy the file check found sound is removed, with the header copies of its set, and
     * marked damaged, so that the repair makes it again from the newest. The number of copies removed.
     */
    uint8_t supersede();

    // Repairs a copy from the others, which hold it the same (DataFile::repair), and the header copies of its set
    bool repair(uint8_t copy);
    bool repairHeaderCopies(uint8_t copy);

private:
    DataFile<MagneticModelHeader> file;
    MagneticCoefficient record = MagneticCoefficient();

    bool wrapField(double latitude, double longitude, double heightKm, double year, magnetic_field_t *result);
};

extern MagneticModel magneticModel;

#endif //NAVIPUTER_MAGNETIC_MODEL_H
