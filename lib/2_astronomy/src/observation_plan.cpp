#include "observation_plan.h"
#include "stars_calc.h"
#include "stars_horizon.h"
#include "ephemeris_files.h"
#include <logging.h>
#include <math.h>
#include <string.h>
#include <unistd.h>

ObservationPlan observationPlan;

// Large, kept off the stack; the plan is made one body at a time
static almanac_t planAlmanac;

bool place_planned_body(const plan_situation_t &situation, const uint8_t body, const double heightOfEye,
                        planned_body_t *placed) {
    placed->body = body;
    placed->placed = false;
    placed->altitude = NAN;
    placed->azimuth = NAN;

    if (!situation.known) {
        return false;
    }

    planAlmanac = almanac_t();
    step0_set_time_body(&planAlmanac, situation.time, body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length && planAlmanac.state != almanac_t::ERROR; i++) {
        calculate_sky_position.bullets[i](&planAlmanac);
    }

    horizon_position_t horizon;
    const bool computed = planAlmanac.state == almanac_t::COMPLETE &&
                          compute_horizon_position(&planAlmanac, situation.position.location, heightOfEye, &horizon);

    if (!computed) {
        LOG_ERROR("ER1406", "Observation plan: body %u could not be placed", (unsigned) body);
        return false;
    }

    placed->placed = true;
    placed->altitude = horizon.observable ? horizon.sextantAltitude : horizon.geometricAltitude;
    placed->azimuth = horizon.azimuth;
    return true;
}

// Placed, and above the sea horizon: put in among the others by azimuth, by insertion, while there is room
static void keep_if_above(const planned_body_t &placed, planned_body_t *bodies, uint32_t *count,
                          const uint32_t capacity, const sky_body_kept kept, void *context) {
    if (!placed.placed || !(placed.altitude >= 0) || *count >= capacity) {
        return;
    }

    if (kept != nullptr) {
        kept(placed, context);
    }

    uint32_t n = *count;

    while (n > 0 && bodies[n - 1].azimuth > placed.azimuth) {
        bodies[n] = bodies[n - 1];
        n--;
    }

    bodies[n] = placed;
    (*count)++;
}

// The solar system's bodies that are seen: not the Earth, nor the Earth-Moon barycentre
uint32_t list_bodies_above_horizon(const plan_situation_t &situation, const double heightOfEye,
                                   planned_body_t *bodies, const uint32_t capacity, const sky_body_kept kept,
                                   void *context) {
    uint32_t count = 0;

    if (!situation.known) {
        return 0;
    }

    const uint32_t stars = starNames.countStars();
    const uint32_t solar = starNames.countSolarBodies();
    const unsigned long started = millis();
    planned_body_t placed;

    for (uint32_t n = 0; n < stars && n < STAR_BIT - 1; n++) {
        place_planned_body(situation, STAR((uint8_t) n), heightOfEye, &placed);
        keep_if_above(placed, bodies, &count, capacity, kept, context);
    }

    for (uint32_t n = 0; n < solar && n < SOLAR_BODY_COUNT; n++) {
        const uint8_t body = SOLAR((uint8_t) n);

        // The Earth-Moon barycentre and the Earth are for the calculations only
        if (!solar_used(body)) {
            continue;
        }

        place_planned_body(situation, body, heightOfEye, &placed);
        keep_if_above(placed, bodies, &count, capacity, kept, context);
    }

    LOG_STATUS("Sky: %lu of %lu bodies above the horizon, in %lu ms", (unsigned long) count,
               (unsigned long) (stars + solar), millis() - started);
    return count;
}

bool ObservationPlan::create(const plan_situation_t &situation) {
    end();
    unlink_own_file(working_path(OBSERVATION_PLAN));
    file = open_own_file(working_path(OBSERVATION_PLAN), FILE_TYPE_OBSERVATION_PLAN, true);

    if (file.primary < 0) {
        LOG_ERROR("ER1407", "Observation plan: %s could not be made", working_path(OBSERVATION_PLAN));
        return false;
    }

    header.setFileDescriptors(file);
    record.setFileDescriptors(file);
    header.reset();
    header.setFileType(FILE_TYPE_OBSERVATION_PLAN);
    header.setNumBodies(0);
    header.setSituation(situation.known ? 1 : 0);
    header.setYear((uint16_t) situation.time.year);
    header.setMonth((uint8_t) situation.time.month);
    header.setDay((uint8_t) situation.time.day);
    header.setHour((uint8_t) situation.time.hour);
    header.setMinute((uint8_t) situation.time.minute);
    header.setSecond((uint8_t) situation.time.second);
    header.setPlaceSource(situation.place);
    header.setPlaceName(situation.placeName);
    header.setLatitude(situation.position.latitude);
    header.setLongitude(situation.position.longitude);
    header.setLocation(0, situation.position.location.x);
    header.setLocation(1, situation.position.location.y);
    header.setLocation(2, situation.position.location.z);

    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1408", "Observation plan: the header of a new plan could not be written");
        end();
        return false;
    }

    readSituation();
    open = true;
    LOG_STATUS("Observation plan made, %s", situation.known ? "with its time and place" : "bodies only");
    return true;
}

bool ObservationPlan::begin() {
    end();

    const char *path = working_path(OBSERVATION_PLAN);

    if (!file_exists(path)) {
        return false;
    }

    if (openSound(path)) {
        readSituation();
        open = true;
        return true;
    }

    // Most misreads are transient: the file opened again, and read from the medium
    LOG_ERROR("ER1410", "Observation plan: %s has no sound header, reading it again", path);
    end();

    if (openSound(path)) {
        LOG_STATUS("Observation plan: sound when read again");
        readSituation();
        open = true;
        return true;
    }

    // Disposable, and of no use unread: deleted, so that a new plan can be made
    LOG_ERROR("ER1418", "Observation plan: %s has no sound header, read again either: deleted", path);
    end();
    unlink_own_file(path);
    return false;
}

// Opened, and its header read; whether that is sound and of a plan. Left open either way, for end()
bool ObservationPlan::openSound(const char *path) {
    file = open_own_file(path, FILE_TYPE_OBSERVATION_PLAN, false);

    if (file.primary < 0) {
        LOG_ERROR("ER1409", "Observation plan: %s could not be opened", path);
        return false;
    }

    header.setFileDescriptors(file);
    record.setFileDescriptors(file);
    header.reset();
    header.read();

    return header.getState() == RecordState::Synced && header.getFileType() == FILE_TYPE_OBSERVATION_PLAN;
}

bool ObservationPlan::exists() const {
    return file_exists(working_path(OBSERVATION_PLAN));
}

void ObservationPlan::end() {
    close_own_file(file);
    open = false;
}

void ObservationPlan::readSituation() {
    planned = plan_situation_t();
    planned.known = header.getSituation() == 1;
    planned.time.year = header.getYear();
    planned.time.month = header.getMonth();
    planned.time.day = header.getDay();
    planned.time.hour = header.getHour();
    planned.time.minute = header.getMinute();
    planned.time.second = header.getSecond();
    planned.place = (plan_place_t) header.getPlaceSource();
    planned.placeName = header.getPlaceName();
    planned.position.latitude = header.getLatitude();
    planned.position.longitude = header.getLongitude();
    planned.position.location = { .x = header.getLocation(0), .y = header.getLocation(1),
                                  .z = header.getLocation(2) };
}

uint32_t ObservationPlan::count() const {
    return open ? header.getNumBodies() : 0;
}

bool ObservationPlan::get(const uint32_t index, planned_body_t *body) {
    if (!open || index >= header.getNumBodies()) {
        return false;
    }

    record.reset();
    record.readAt(index);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1411", "Observation plan: body %lu is not sound", (unsigned long) index);
        return false;
    }

    body->body = record.getBody();
    body->altitude = record.getAltitude();
    body->azimuth = record.getAzimuth();
    body->placed = !isnan(body->altitude) && !isnan(body->azimuth);
    return true;
}

bool ObservationPlan::add(const uint8_t body, const double heightOfEye, planned_body_t *added) {
    if (!open) {
        return false;
    }

    place_planned_body(planned, body, heightOfEye, added);

    const uint32_t index = header.getNumBodies();
    record.reset();
    record.placeAt(index);
    record.setBody(body);
    record.setAltitude(added->altitude);
    record.setAzimuth(added->azimuth);
    record.saveInto(file.primary);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1412", "Observation plan: body %lu could not be written", (unsigned long) index);
        return false;
    }

    header.setNumBodies(index + 1);
    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1413", "Observation plan: the header could not be written after body %lu", (unsigned long) index);
    }

    return saved;
}

bool ObservationPlan::remove(const uint8_t body) {
    if (!open) {
        return false;
    }

    const uint32_t count = header.getNumBodies();
    uint32_t kept = 0;

    for (uint32_t n = 0; n < count; n++) {
        record.reset();
        record.readAt(n);

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER1414", "Observation plan: body %lu could not be read to move it", (unsigned long) n);
            return false;
        }

        if (record.getBody() == body) {
            continue;
        }

        if (kept != n) {
            record.placeAt(kept);
            record.saveInto(file.primary);
        }

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER1415", "Observation plan: body %lu could not be moved to %lu", (unsigned long) n,
                      (unsigned long) kept);
            return false;
        }

        kept++;
    }

    header.setNumBodies(kept);
    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1416", "Observation plan: the header could not be written after taking out body %u",
                  (unsigned) body);
        return false;
    }

    // The lines left past the header cut off, on both media, so that the file check finds none there; synced, so that
    // the card's file system keeps the new length
    const off_t length =
        (off_t) (ObservationPlanHeader::bufferLength + (size_t) kept * ObservationPlanRecord::bufferLength);
    const bool cut = ftruncate(file.primary, length) == 0 && fsync(file.primary) == 0;
    const bool mirrorCut = file.mirror < 0 || (ftruncate(file.mirror, length) == 0 && fsync(file.mirror) == 0);

    if (!cut || !mirrorCut) {
        LOG_ERROR("ER1417", "Observation plan: could not be cut to %lu bodies", (unsigned long) kept);
        return false;
    }

    LOG_STATUS("Observation plan: body %u taken out, %lu left", (unsigned) body, (unsigned long) kept);
    return true;
}

bool ObservationPlan::clear() {
    end();
    return unlink_own_file(working_path(OBSERVATION_PLAN));
}

// Every header saved carries the write mark of this boot
bool ObservationPlan::saveHeader() {
    header.markWrite();
    header.saveInto(file.primary);

    return header.getState() == RecordState::Synced;
}
