#include "magnetic_model.h"
#include <logging.h>
#include <calendar.h>
#include <records.h>
#include <fcntl.h>
#include <unistd.h>
#include <math.h>

// WGS 84, km
static constexpr double WGS84_A = 6378.137;
static constexpr double WGS84_F = 1 / 298.257223563;
static constexpr double WGS84_E2 = WGS84_F * (2 - WGS84_F);

// cos of the geocentric latitude below which the place is taken for a pole: some 6 m from it
static constexpr double POLE_COS = 1e-6;

MagneticModel magneticModel;

uint32_t magnetic_model_records(const MagneticModelHeader &header) {
    return header.getNumCoefficients();
}

// The record's place: n the slower, 1 <= n, 0 <= m <= n (NaviFication formats/magnetic_model.toml)
static uint32_t coefficient_order(const uint32_t n, const uint32_t m) {
    return n * (n + 1) / 2 + m - 1;
}

double decimal_year(const timepoint_t &time) {
    const int64_t first = days_from_date(time.year, 1, 1);
    const int64_t days = days_from_date(time.year + 1, 1, 1) - first;
    const double gone = (double) (days_from_date(time.year, time.month, time.day) - first) +
                        (time.hour + time.minute / 60.0 + time.second / 3600.0) / 24;

    return time.year + gone / (double) days;
}

MagneticModel::MagneticModel()
    : file(FILE_NAME_MAGNETIC_MODEL, FILE_TYPE_MAGNETIC_MODEL, MagneticCoefficient::bufferLength,
           magnetic_model_records) {
}

bool MagneticModel::field(const double latitude, const double longitude, const double heightKm, const double year,
                          magnetic_field_t *result) {
    const bool found = wrapField(latitude, longitude, heightKm, year, result);
    file.close();

    return found;
}

bool MagneticModel::field(const position_coords &position, const timepoint_t &time, magnetic_field_t *result) {
    return field(position.latitude, position.longitude, 0, decimal_year(time), result);
}

/*
 * The model's equations (WMM technical report): the geodetic place turned into geocentric spherical coordinates; the
 * coefficients at the date; the field X' north, Y' east, Z' down as sums over the Schmidt semi-normalised associated
 * Legendre functions of the sine of the geocentric latitude; X' and Z' turned back through the difference of the two
 * latitudes. The functions of degree n follow from those of n - 1 and n - 2, so three rows are kept, not a table, and
 * the coefficients are read as they come, n the slower.
 */
bool MagneticModel::wrapField(const double latitude, const double longitude, const double heightKm, const double year,
                              magnetic_field_t *result) {
    const double phi = latitude * DEG_TO_RAD;
    const double lambda = longitude * DEG_TO_RAD;
    const double rc = WGS84_A / sqrt(1 - WGS84_E2 * sin(phi) * sin(phi));
    const double pAxis = (rc + heightKm) * cos(phi);
    const double zAxis = (rc * (1 - WGS84_E2) + heightKm) * sin(phi);
    const double r = sqrt(pAxis * pAxis + zAxis * zAxis);
    const double phiC = asin(zAxis / r);
    const double x = sin(phiC);
    const double c = cos(phiC);

    if (c < POLE_COS) {
        LOG_ERROR("ER1901", "Magnetic field at %.6f %.6f: at a pole, where north is no direction", latitude, longitude);
        return false;
    }

    double before[MAGNETIC_MOST_DEGREE + 1] = {};       // P of degree n - 2
    double last[MAGNETIC_MOST_DEGREE + 1] = {};         // n - 1
    double row[MAGNETIC_MOST_DEGREE + 1] = {};          // n
    double sumNorth = 0;
    double sumEast = 0;
    double sumDown = 0;
    int copy = -1;
    uint32_t degree = 0;
    double epoch = 0;
    double radius = 0;

    last[0] = 1;

    for (uint32_t n = 1; degree == 0 || n <= degree; n++) {
        // Of degree n: P(n, n) from P(n - 1, n - 1), the others from the two rows before
        row[n] = n == 1 ? c : sqrt((2.0 * n - 1) / (2.0 * n)) * c * last[n - 1];

        for (uint32_t m = 0; m < n; m++) {
            row[m] = ((2.0 * n - 1) * x * last[m] - sqrt((double) (n - 1) * (n - 1) - (double) m * m) * before[m]) /
                     sqrt((double) n * n - (double) m * m);
        }

        for (uint32_t m = 0; m <= n; m++) {
            const uint32_t order = coefficient_order(n, m);
            const RecordState state = file.read(record, [order](const MagneticModelHeader &header) -> uint32_t {
                return order < header.getNumCoefficients() ? order : NOT_IN_COPY;
            });

            if (state != RecordState::Synced) {
                LOG_ERROR("ER1902", "Magnetic model: coefficient %lu, n %lu m %lu, in no copy sound",
                          (unsigned long) order, (unsigned long) n, (unsigned long) m);
                return false;
            }

            // Every coefficient of one model: the copy the first came from
            if (copy < 0) {
                copy = file.copyOpen();
                degree = file.header.getDegree();
                epoch = file.header.getEpoch();
                radius = file.header.getReferenceRadius();
                result->model = file.header.getModel();
                result->validUntil = file.header.getValidUntil();
            }

            if (degree == 0 || degree > MAGNETIC_MOST_DEGREE || radius <= 0) {
                LOG_ERROR("ER1903", "Magnetic model: degree %lu, reference radius %.1f km; the device runs up to %u",
                          (unsigned long) degree, radius, (unsigned) MAGNETIC_MOST_DEGREE);
                return false;
            }

            if (file.copyOpen() != copy) {
                LOG_ERROR("ER1904", "Magnetic model: coefficient %lu came from copy %d, the others from copy %d",
                          (unsigned long) order, file.copyOpen() + 1, copy + 1);
                return false;
            }

            if (record.getN() != n || record.getM() != m) {
                LOG_ERROR("ER1905", "Magnetic model: coefficient %lu holds n %u m %u, its place n %lu m %lu",
                          (unsigned long) order, (unsigned) record.getN(), (unsigned) record.getM(),
                          (unsigned long) n, (unsigned long) m);
                return false;
            }

            const double dt = year - epoch;
            const double g = record.getG() + dt * record.getGDot();
            const double h = record.getH() + dt * record.getHDot();
            const double ratio = pow(radius / r, (double) n + 2);
            const double cosML = cos(m * lambda);
            const double sinML = sin(m * lambda);
            const double above = m <= n - 1 ? last[m] : 0;
            const double derivative = (sqrt((double) n * n - (double) m * m) * above - n * x * row[m]) / c;

            sumNorth -= ratio * (g * cosML + h * sinML) * derivative;
            sumEast += ratio * m * (g * sinML - h * cosML) * row[m];
            sumDown -= ratio * (n + 1) * (g * cosML + h * sinML) * row[m];
        }

        memcpy(before, last, sizeof(before));
        memcpy(last, row, sizeof(last));
    }

    // Extrapolated a span beyond its own, a model is no longer a model: the time not set, or a model long out of date
    const double length = result->validUntil - epoch;

    if (year < epoch - length || year > result->validUntil + length) {
        LOG_ERROR("ER1908", "Magnetic model %s, %.1f to %.1f: no variation for %.2f, a span or more beyond it",
                  result->model.buffer, epoch, result->validUntil, year);
        return false;
    }

    const double turn = phiC - phi;
    result->north = sumNorth * cos(turn) - sumDown * sin(turn);
    result->east = sumEast / c;
    result->down = sumNorth * sin(turn) + sumDown * cos(turn);
    result->horizontal = sqrt(result->north * result->north + result->east * result->east);
    result->variation = atan2(result->east, result->north) * RAD_TO_DEG;
    result->year = year;
    result->epoch = epoch;
    result->beyondSpan = year < epoch || year > result->validUntil;
    result->zone = result->horizontal < MAGNETIC_BLACKOUT_H ? COMPASS_BLACKOUT
                   : result->horizontal < MAGNETIC_CAUTION_H ? COMPASS_CAUTION : COMPASS_SOUND;

    return true;
}

bool MagneticModel::span(file_text_12 *model, double *epoch, double *validUntil) {
    const bool opened = file.openAny();

    if (opened) {
        *model = file.header.getModel();
        *epoch = file.header.getEpoch();
        *validUntil = file.header.getValidUntil();
    }

    file.close();
    return opened;
}

// The epoch of a copy's header, read on its own; false if the copy is not there or its header is not sound
static bool copy_epoch(const uint8_t copy, double *epoch) {
    char path[DATA_PATH_LENGTH];
    MagneticModelHeader header;

    const bool pathMade = data_copy_reachable(copy) &&
                          data_copy_path(copy, FILE_NAME_MAGNETIC_MODEL, path, sizeof(path));
    const int descriptor = pathMade && file_exists(path) ? open_file(path, O_RDONLY) : -1;

    if (descriptor < 0) {
        return false;
    }

    header.setFileDescriptor(descriptor);
    header.reset();
    header.read();
    close(descriptor);

    const bool sound = header.getState() == RecordState::Synced && header.getFileType() == FILE_TYPE_MAGNETIC_MODEL;
    *epoch = sound ? header.getEpoch() : 0;

    return sound;
}

uint8_t MagneticModel::supersede() {
    const uint8_t slot = data_file_slot(FILE_TYPE_MAGNETIC_MODEL, 0);
    const uint8_t copies = data_file_copies(FILE_TYPE_MAGNETIC_MODEL);
    double epochs[DATA_COPIES] = {};
    bool read[DATA_COPIES] = {};
    double newest = 0;
    int source = -1;

    file.close();

    for (uint8_t copy = 0; copy < copies; copy++) {
        read[copy] = copy_epoch(copy, &epochs[copy]);
        const copy_health_t &health = file_copy_health(slot, copy);
        const bool sound = read[copy] && health.lastCheckSound && !health.damaged;

        if (sound && (source < 0 || epochs[copy] > newest)) {
            newest = epochs[copy];
            source = copy;
        }
    }

    uint8_t removed = 0;
    char path[DATA_PATH_LENGTH];

    for (uint8_t copy = 0; source >= 0 && copy < copies; copy++) {
        if (!read[copy] || epochs[copy] >= newest) {
            continue;
        }

        LOG_STATUS("Magnetic model: copy %u holds the model of %.1f, copy %u that of %.1f; made again from it",
                   (unsigned) copy + 1, epochs[copy], (unsigned) source + 1, newest);

        const bool pathMade = data_copy_path(copy, FILE_NAME_MAGNETIC_MODEL, path, sizeof(path));
        if (!pathMade || unlink(path) != 0) {
            LOG_ERROR("ER1906", "Magnetic model: copy %u, of an older model, could not be removed", (unsigned) copy + 1);
            continue;
        }

        file_copy_health(slot, copy).damaged = true;
        removed++;

        // Its set's header copies hold the older header too, and would be taken for the copy's
        copy_health_t &first = file_copy_health(slot, data_set_first_copy(copy));

        for (uint8_t number = 0; number < data_header_copies(copy); number++) {
            const bool headerPath = data_header_copy_path(copy, number, FILE_NAME_MAGNETIC_MODEL, path, sizeof(path));

            if (headerPath && file_exists(path)) {
                unlink(path);
            }

            first.headerCopyDamaged[number] = true;
        }
    }

    return removed;
}

bool MagneticModel::repair(const uint8_t copy) {
    return file.repair(copy, record, DataFile<MagneticModelHeader>::sameHeader);
}

bool MagneticModel::repairHeaderCopies(const uint8_t copy) {
    return file.repairHeaderCopies(copy);
}
