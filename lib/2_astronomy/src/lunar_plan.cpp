#include "lunar_distance.h"
#include <logging.h>
#include <math.h>
#include <string.h>
#include <unistd.h>

LunarPlan lunarPlan;

bool LunarPlan::create(const plan_situation_t &situation) {
    end();

    if (!situation.known) {
        LOG_ERROR("ER1424", "Lunar plan: no time and place to make it for");
        return false;
    }

    unlink_own_file(working_path(LUNAR_PLAN));
    file = open_own_file(working_path(LUNAR_PLAN), FILE_TYPE_LUNAR_PLAN, true);

    if (file.primary < 0) {
        LOG_ERROR("ER1425", "Lunar plan: %s could not be made", working_path(LUNAR_PLAN));
        return false;
    }

    header.setFileDescriptors(file);
    record.setFileDescriptors(file);
    header.reset();
    header.setFileType(FILE_TYPE_LUNAR_PLAN);
    header.setNumPairs(0);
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
        LOG_ERROR("ER1426", "Lunar plan: the header of a new plan could not be written");
        end();
        return false;
    }

    readSituation();
    open = true;
    LOG_STATUS("Lunar plan made");
    return true;
}

bool LunarPlan::begin() {
    end();

    const char *path = working_path(LUNAR_PLAN);

    if (!file_exists(path)) {
        return false;
    }

    if (openSound(path)) {
        readSituation();
        open = true;
        return true;
    }

    // Most misreads are transient: the file opened again, and read from the medium
    LOG_ERROR("ER1427", "Lunar plan: %s has no sound header, reading it again", path);
    end();

    if (openSound(path)) {
        LOG_STATUS("Lunar plan: sound when read again");
        readSituation();
        open = true;
        return true;
    }

    // Disposable, and of no use unread: deleted, so that a new plan can be made
    LOG_ERROR("ER1428", "Lunar plan: %s has no sound header, read again either: deleted", path);
    end();
    unlink_own_file(path);
    return false;
}

// Opened, and its header read; whether that is sound and of a lunar plan. Left open either way, for end()
bool LunarPlan::openSound(const char *path) {
    file = open_own_file(path, FILE_TYPE_LUNAR_PLAN, false);

    if (file.primary < 0) {
        LOG_ERROR("ER1429", "Lunar plan: %s could not be opened", path);
        return false;
    }

    header.setFileDescriptors(file);
    record.setFileDescriptors(file);
    header.reset();
    header.read();

    return header.getState() == RecordState::Synced && header.getFileType() == FILE_TYPE_LUNAR_PLAN;
}

void LunarPlan::end() {
    close_own_file(file);
    open = false;
}

void LunarPlan::readSituation() {
    planned = plan_situation_t();
    planned.known = true;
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

uint32_t LunarPlan::count() const {
    return open ? header.getNumPairs() : 0;
}

bool LunarPlan::get(const uint32_t index, lunar_pair_t *pair) {
    if (!open || index >= header.getNumPairs()) {
        return false;
    }

    record.reset();
    record.readAt(index);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1430", "Lunar plan: pair %lu is not sound", (unsigned long) index);
        return false;
    }

    *pair = lunar_pair_t();
    pair->body = record.getBody();
    pair->at.farLimb = record.getFarLimb() != 0;
    pair->at.distance = record.getDistance();
    pair->rate = record.getRate();
    return true;
}

bool LunarPlan::holds(const uint8_t body) {
    lunar_pair_t pair;
    bool held = false;

    for (uint32_t n = 0; n < count() && !held; n++) {
        held = get(n, &pair) && pair.body == body;
    }

    return held;
}

bool LunarPlan::add(const lunar_pair_t &pair) {
    if (!open) {
        return false;
    }

    const uint32_t index = header.getNumPairs();
    record.reset();
    record.placeAt(index);
    record.setBody(pair.body);
    record.setFarLimb(pair.at.farLimb ? 1 : 0);
    record.setDistance(pair.at.distance);
    record.setRate(pair.rate);
    record.saveInto(file.primary);

    if (record.getState() != RecordState::Synced) {
        LOG_ERROR("ER1431", "Lunar plan: pair %lu could not be written", (unsigned long) index);
        return false;
    }

    header.setNumPairs(index + 1);
    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1432", "Lunar plan: the header could not be written after pair %lu", (unsigned long) index);
    }

    return saved;
}

bool LunarPlan::remove(const uint8_t body) {
    if (!open) {
        return false;
    }

    const uint32_t total = header.getNumPairs();
    uint32_t kept = 0;

    for (uint32_t n = 0; n < total; n++) {
        record.reset();
        record.readAt(n);

        if (record.getState() != RecordState::Synced) {
            LOG_ERROR("ER1433", "Lunar plan: pair %lu could not be read to move it", (unsigned long) n);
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
            LOG_ERROR("ER1434", "Lunar plan: pair %lu could not be moved to %lu", (unsigned long) n,
                      (unsigned long) kept);
            return false;
        }

        kept++;
    }

    header.setNumPairs(kept);
    const bool saved = saveHeader();

    if (!saved) {
        LOG_ERROR("ER1435", "Lunar plan: the header could not be written after taking out body %u", (unsigned) body);
        return false;
    }

    // The lines left past the header cut off, on both media, so that the file check finds none there
    const off_t length = (off_t) (LunarPlanHeader::bufferLength + (size_t) kept * LunarPlanRecord::bufferLength);
    const bool cut = ftruncate(file.primary, length) == 0 && fsync(file.primary) == 0;
    const bool mirrorCut = file.mirror < 0 || (ftruncate(file.mirror, length) == 0 && fsync(file.mirror) == 0);

    if (!cut || !mirrorCut) {
        LOG_ERROR("ER1436", "Lunar plan: could not be cut to %lu pairs", (unsigned long) kept);
        return false;
    }

    LOG_STATUS("Lunar plan: body %u taken out, %lu left", (unsigned) body, (unsigned long) kept);
    return true;
}

bool LunarPlan::clear() {
    end();
    return unlink_own_file(working_path(LUNAR_PLAN));
}

// Every header saved carries the write mark of this boot
bool LunarPlan::saveHeader() {
    header.markWrite();
    header.saveInto(file.primary);

    return header.getState() == RecordState::Synced;
}
