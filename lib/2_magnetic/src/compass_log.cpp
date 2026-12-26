#include "compass_log.h"
#include "headings.h"
#include <observation_plan.h>
#include <stars_calc.h>
#include <angles.h>
#include <logging.h>
#include <fcntl.h>
#include <unistd.h>
#include <math.h>

CompassLog compassLog = CompassLog(COMPASS_LOG);

// Observations made in this boot, for the creator's sequence: with the device and the boot, never repeated
static uint16_t madeThisBoot = 0;

// Every change of any log, for the curve's cache
static uint32_t changes = 0;

uint32_t compass_log_changes() {
    return changes;
}

double observation_deviation(const compass_observation_t &observation) {
    const double deviation = observation.reference - observation.compass - observation.variation;
    return deviation - 360 * floor((deviation + 180) / 360);
}

bool body_observation(const uint8_t body, const timepoint_t &time, const position_coords &place,
                      const double heightOfEye, const double compass, compass_observation_t *observation,
                      bool *caution) {
    plan_situation_t at;
    at.known = true;
    at.time = time;
    at.position = place;
    planned_body_t placed;
    variation_t variation;

    const bool found = place_planned_body(at, body, heightOfEye, &placed);
    const bool varied = found && variation_found(place, time, &variation);

    if (!varied) {
        LOG_ERROR("ER1920", "Compass log: body %u at %.4f %.4f, %s", (unsigned) body, place.latitude, place.longitude,
                  found ? "no variation there" : "could not be placed");
        return false;
    }

    timepoint_t dated = time;
    compute_julian_date(&dated);

    *observation = compass_observation_t();
    observation->kind = COMPASS_BODY;
    observation->compass = compass;
    observation->reference = rad2deg(placed.azimuth);
    observation->variation = variation.degrees;
    observation->body = body;
    observation->julianDate = dated.julianDate;
    observation->latitude = place.latitude;
    observation->longitude = place.longitude;

    if (caution != nullptr) {
        *caution = variation.noCompass || variation.caution;
    }

    return true;
}

static bool same_creator(const compass_identity_t &a, const compass_identity_t &b) {
    return a.device == b.device && a.boot == b.boot && a.sequence == b.sequence;
}


// ************** Records

static void observation_into_record(const compass_observation_t &observation, CompassRecord &record) {
    record.placeAt(observation.slot);
    record.setCreatorDeviceHigh((uint16_t) (observation.creator.device >> 32));
    record.setCreatorDeviceLow((uint32_t) observation.creator.device);
    record.setCreatorBoot(observation.creator.boot);
    record.setCreatorSequence(observation.creator.sequence);
    record.setVersion(observation.version);
    record.setKind(observation.kind);
    record.setUsed(observation.used ? 1 : 0);
    record.setCompass(observation.compass);
    record.setReference(observation.reference);
    record.setVariation(observation.variation);
    record.setBody(observation.body);
    record.setJulianDate(observation.julianDate);
    record.setLatitude(observation.latitude);
    record.setLongitude(observation.longitude);
}

static void observation_from_record(const CompassRecord &record, compass_observation_t *observation) {
    *observation = compass_observation_t();
    observation->slot = record.getSlot();
    observation->creator.device = ((uint64_t) record.getCreatorDeviceHigh() << 32) | record.getCreatorDeviceLow();
    observation->creator.boot = record.getCreatorBoot();
    observation->creator.sequence = record.getCreatorSequence();
    observation->version = record.getVersion();
    observation->kind = record.getKind() == COMPASS_BODY ? COMPASS_BODY : COMPASS_CARD;
    observation->used = record.getUsed() != 0;
    observation->compass = record.getCompass();
    observation->reference = record.getReference();
    observation->variation = record.getVariation();
    observation->body = record.getBody();
    observation->julianDate = record.getJulianDate();
    observation->latitude = record.getLatitude();
    observation->longitude = record.getLongitude();
}


// ************** The file

bool CompassLog::begin() {
    end();

    // The device's own on both media; another, the one file. O_CREAT alone fails on the card: opened, or made
    const bool present = !own && file_exists(path());
    file = own ? open_own_file(path(), FILE_TYPE_COMPASS_LOG, true) : own_file_t();
    file.primary = own ? file.primary
                       : present ? open_file(path(), O_RDWR) : open_file(path(), O_RDWR | O_CREAT | O_EXCL, 0666);

    if (file.primary < 0) {
        LOG_ERROR("ER1909", "Compass log %s could not be opened", path());
        return false;
    }

    header.setFileDescriptors(file);
    record.setFileDescriptors(file);
    header.reset();
    header.read();

    // A file just made holds nothing: it gets its header. One that holds anything must have a sound header
    const off_t length = lseek(file.primary, 0, SEEK_END);

    if (length == 0) {
        return startEmpty();
    }

    if (header.getState() != RecordState::Synced || header.getFileType() != FILE_TYPE_COMPASS_LOG) {
        LOG_ERROR("ER1910", "Compass log %s has no sound header; the file check and repair see to it", path());
        end();
        return false;
    }

    open = true;
    return true;
}

void CompassLog::end() {
    close_own_file(file);
    open = false;
}

bool CompassLog::startEmpty() {
    header.reset();
    header.setFileType(FILE_TYPE_COMPASS_LOG);
    header.setNumObservations(0);

    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1911", "Compass log %s: the header of an empty log could not be written", path());
        end();
        return false;
    }

    open = true;
    return true;
}

// Every header saved carries the write mark of this boot
bool CompassLog::saveHeader() {
    header.markWrite();
    header.saveInto(file.primary);
    changes++;

    return header.getState() == RecordState::Synced;
}

bool CompassLog::saveObservation(const compass_observation_t &observation) {
    record.reset();
    observation_into_record(observation, record);
    record.saveInto(file.primary);
    changes++;

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1912", "Compass log: observation %lu could not be written", (unsigned long) observation.slot);
        return false;
    }

    return true;
}

uint32_t CompassLog::count() const {
    return open ? header.getNumObservations() : 0;
}

bool CompassLog::get(const uint32_t slot, compass_observation_t *observation) {
    if (!open || slot >= header.getNumObservations()) {
        return false;
    }

    record.reset();
    record.readAt(slot);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1913", "Compass log: observation %lu is not sound", (unsigned long) slot);
        return false;
    }

    observation_from_record(record, observation);
    return true;
}

// Each change written line first, header second, so that a write cut short leaves the header behind its lines
bool CompassLog::add(compass_observation_t *observation) {
    if (!open) {
        return false;
    }

    const write_mark_t mark = current_write_mark();
    observation->slot = header.getNumObservations();
    observation->creator.device = mark.device;
    observation->creator.boot = mark.boot;
    observation->creator.sequence = madeThisBoot++;
    observation->version = 1;

    const bool written = saveObservation(*observation);

    if (!written) {
        return false;
    }

    header.setNumObservations(observation->slot + 1);
    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1914", "Compass log: the header could not be written after observation %lu",
                  (unsigned long) observation->slot);
        return false;
    }

    LOG_STATUS("Compass log: observation %lu added, compass %.1f, deviation %.1f", (unsigned long) observation->slot,
               observation->compass, observation_deviation(*observation));
    return true;
}

bool CompassLog::setUsed(const uint32_t slot, const bool used) {
    compass_observation_t observation;
    const bool read = get(slot, &observation);

    if (!read) {
        return false;
    }

    observation.used = used;
    observation.version++;

    return saveObservation(observation) && saveHeader();
}

bool CompassLog::remove(const uint32_t slot) {
    const uint32_t total = count();

    if (slot >= total) {
        return false;
    }

    compass_observation_t observation;

    for (uint32_t n = slot + 1; n < total; n++) {
        const bool read = get(n, &observation);

        if (!read) {
            LOG_ERROR("ER1915", "Compass log: observation %lu could not be read to move it", (unsigned long) n);
            return false;
        }

        observation.slot = n - 1;
        const bool moved = saveObservation(observation);

        if (!moved) {
            return false;
        }
    }

    header.setNumObservations(total - 1);
    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1916", "Compass log: the header could not be written after taking out observation %lu",
                  (unsigned long) slot);
        return false;
    }

    // The line left past the header cut off, on both media, so that the file check finds none there
    const off_t length = (off_t) (CompassLogHeader::bufferLength + (size_t) (total - 1) * CompassRecord::bufferLength);
    const bool cut = ftruncate(file.primary, length) == 0 && fsync(file.primary) == 0;
    const bool mirrorCut = file.mirror < 0 || (ftruncate(file.mirror, length) == 0 && fsync(file.mirror) == 0);

    if (!cut || !mirrorCut) {
        LOG_ERROR("ER1917", "Compass log: could not be cut to %lu observations", (unsigned long) total - 1);
        return false;
    }

    LOG_STATUS("Compass log: observation %lu taken out, %lu left", (unsigned long) slot, (unsigned long) total - 1);
    return true;
}

bool CompassLog::clear() {
    if (!open) {
        return false;
    }

    header.setNumObservations(0);
    const bool saved = saveHeader();
    const off_t length = (off_t) CompassLogHeader::bufferLength;
    const bool cut = saved && ftruncate(file.primary, length) == 0 && fsync(file.primary) == 0;
    const bool mirrorCut = file.mirror < 0 || (ftruncate(file.mirror, length) == 0 && fsync(file.mirror) == 0);

    if (!cut || !mirrorCut) {
        LOG_ERROR("ER1918", "Compass log: could not be made empty");
        return false;
    }

    LOG_STATUS("Compass log: every observation taken out");
    return true;
}

bool CompassLog::take(const compass_observation_t &observation, bool *added, bool *updated) {
    *added = false;
    *updated = false;

    compass_observation_t held;

    for (uint32_t slot = 0; slot < count(); slot++) {
        const bool read = get(slot, &held);

        if (!read) {
            return false;
        }

        if (!same_creator(held.creator, observation.creator)) {
            continue;
        }

        if (observation.version <= held.version) {
            return true;
        }

        compass_observation_t newer = observation;
        newer.slot = slot;
        *updated = saveObservation(newer) && saveHeader();
        return *updated;
    }

    compass_observation_t taken = observation;
    taken.slot = count();
    const bool written = saveObservation(taken);

    if (!written) {
        return false;
    }

    header.setNumObservations(taken.slot + 1);
    *added = saveHeader();
    return *added;
}

bool merge_compass_logs(CompassLog &from, CompassLog &into, uint32_t *added, uint32_t *updated) {
    *added = 0;
    *updated = 0;

    compass_observation_t observation;

    for (uint32_t slot = 0; slot < from.count(); slot++) {
        bool one = false;
        bool other = false;
        const bool merged = from.get(slot, &observation) && into.take(observation, &one, &other);

        if (!merged) {
            LOG_ERROR("ER1919", "Compass log: observation %lu of %s could not be merged", (unsigned long) slot,
                      from.path());
            return false;
        }

        *added += one ? 1 : 0;
        *updated += other ? 1 : 0;
    }

    LOG_STATUS("Compass log: %lu observations added, %lu updated from %s", (unsigned long) *added,
               (unsigned long) *updated, from.path());
    return true;
}
