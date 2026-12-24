#include "result_log.h"

// Record bodies

void ResultRecord::setEntry(const result_entry_t &entry) {
    const fix_result_t &fix = entry.fix;

    updateShort(4, entry.earliestObservation.year);
    updateByte(6, entry.earliestObservation.month);
    updateByte(7, entry.earliestObservation.day);
    updateByte(8, entry.earliestObservation.hour);
    updateByte(9, entry.earliestObservation.minute);
    updateByte(10, entry.earliestObservation.second);
    updateByte(11, fix.outcome);
    updateByte(12, fix.shape);
    updateByte(13, fix.legendary ? 1 : 0);
    updateDouble(14, fix.position.latitude);
    updateDouble(22, fix.position.longitude);
    updateDouble(30, fix.position.location.x);
    updateDouble(38, fix.position.location.y);
    updateDouble(46, fix.position.location.z);
    updateDouble(54, fix.cep50);
    updateDouble(62, fix.cep75);
    updateDouble(70, fix.shapeRatio);
    updateDouble(78, fix.shapeRatioThreshold);
    updateInteger(86, fix.sightCount);
    updateInteger(90, fix.inaccurateCount);
    updateInteger(94, fix.suspectCount);
    updateInteger(98, fix.usedCount);
    updateInteger(102, fix.interceptCount);
    updateInteger(106, fix.poolCount);
    updateInteger(110, fix.selectedCount);
    updateInteger(114, fix.iterations);
    updateInteger(118, entry.firstObservation);
    updateInteger(122, entry.observationCount);
    updateInteger(126, entry.firstIntercept);
    updateInteger(130, entry.interceptCount);
    updateDouble(134, fix.runCourse);
    updateDouble(142, fix.runSpeed);
    updateDouble(150, fix.runDistance);
    updateShort(158, fix.fixTime.year);
    updateByte(160, fix.fixTime.month);
    updateByte(161, fix.fixTime.day);
    updateByte(162, fix.fixTime.hour);
    updateByte(163, fix.fixTime.minute);
    updateByte(164, fix.fixTime.second);
}


void ResultRecord::getEntry(result_entry_t *entry) const {
    fix_result_t *fix = &entry->fix;

    entry->earliestObservation.year = getShort(4);
    entry->earliestObservation.month = getByte(6);
    entry->earliestObservation.day = getByte(7);
    entry->earliestObservation.hour = getByte(8);
    entry->earliestObservation.minute = getByte(9);
    entry->earliestObservation.second = getByte(10);
    fix->outcome = static_cast<decltype(fix->outcome)>(getByte(11));
    fix->shape = static_cast<decltype(fix->shape)>(getByte(12));
    fix->legendary = getByte(13) != 0;
    fix->position.latitude = getDouble(14);
    fix->position.longitude = getDouble(22);
    fix->position.location = { .x = getDouble(30), .y = getDouble(38), .z = getDouble(46) };
    fix->cep50 = getDouble(54);
    fix->cep75 = getDouble(62);
    fix->shapeRatio = getDouble(70);
    fix->shapeRatioThreshold = getDouble(78);
    fix->sightCount = getInteger(86);
    fix->inaccurateCount = getInteger(90);
    fix->suspectCount = getInteger(94);
    fix->usedCount = getInteger(98);
    fix->interceptCount = getInteger(102);
    fix->poolCount = getInteger(106);
    fix->selectedCount = getInteger(110);
    fix->iterations = getInteger(114);
    entry->firstObservation = getInteger(118);
    entry->observationCount = getInteger(122);
    entry->firstIntercept = getInteger(126);
    entry->interceptCount = getInteger(130);
    fix->runCourse = getDouble(134);
    fix->runSpeed = getDouble(142);
    fix->runDistance = getDouble(150);
    fix->fixTime.year = getShort(158);
    fix->fixTime.month = getByte(160);
    fix->fixTime.day = getByte(161);
    fix->fixTime.hour = getByte(162);
    fix->fixTime.minute = getByte(163);
    fix->fixTime.second = getByte(164);
}


void ResultObservationRecord::setEntry(const result_observation_t &entry) {
    updateInteger(4, entry.number);
    updateByte(8, entry.state);
    updateByte(9, entry.body);
    updateShort(10, entry.time.year);
    updateByte(12, entry.time.month);
    updateByte(13, entry.time.day);
    updateByte(14, entry.time.hour);
    updateByte(15, entry.time.minute);
    updateByte(16, entry.time.second);
    updateDouble(17, entry.rawSight);
    updateByte(25, static_cast<uint8_t>(entry.limb));
    updateDouble(26, entry.indexCompensation);
    updateDouble(34, entry.heightOfEye);
    updateDouble(42, entry.observedAltitude);
    updateDouble(50, entry.azimuth);
    updateDouble(58, entry.rightAscension);
    updateDouble(66, entry.declination);
    updateDouble(74, entry.greenwichHourAngle);
    updateDouble(82, entry.residual);
}


void ResultObservationRecord::getEntry(result_observation_t *entry) const {
    entry->number = getInteger(4);
    entry->state = getByte(8);
    entry->body = getByte(9);
    entry->time.year = getShort(10);
    entry->time.month = getByte(12);
    entry->time.day = getByte(13);
    entry->time.hour = getByte(14);
    entry->time.minute = getByte(15);
    entry->time.second = getByte(16);
    entry->rawSight = getDouble(17);
    entry->limb = static_cast<int8_t>(getByte(25));
    entry->indexCompensation = getDouble(26);
    entry->heightOfEye = getDouble(34);
    entry->observedAltitude = getDouble(42);
    entry->azimuth = getDouble(50);
    entry->rightAscension = getDouble(58);
    entry->declination = getDouble(66);
    entry->greenwichHourAngle = getDouble(74);
    entry->residual = getDouble(82);
}


void ResultInterceptRecord::setEntry(const result_intercept_t &entry) {
    updateInteger(4, entry.leftObservation);
    updateInteger(8, entry.rightObservation);
    updateByte(12, entry.averaged ? 1 : 0);
    updateDouble(13, entry.location.x);
    updateDouble(21, entry.location.y);
    updateDouble(29, entry.location.z);
}


void ResultInterceptRecord::getEntry(result_intercept_t *entry) const {
    entry->leftObservation = getInteger(4);
    entry->rightObservation = getInteger(8);
    entry->averaged = getByte(12) != 0;
    entry->location = { .x = getDouble(13), .y = getDouble(21), .z = getDouble(29) };
}


void TimeRecord::setEntry(const time_entry_t &entry) {
    setMethod(entry.method);
    setBody(entry.body);
    setWatchYear((uint16_t) entry.watch.year);
    setWatchMonth((uint8_t) entry.watch.month);
    setWatchDay((uint8_t) entry.watch.day);
    setWatchHour((uint8_t) entry.watch.hour);
    setWatchMinute((uint8_t) entry.watch.minute);
    setWatchSecond((uint8_t) entry.watch.second);
    setMeasured(entry.measured);
    setIndexCorrection(entry.indexCorrection);
    setPlaceSource(entry.placeSource);
    setPlaceName(entry.placeName);
    setLatitude(entry.latitude);
    setLongitude(entry.longitude);
    setOutcome(entry.outcome);
    setFoundYear((uint16_t) entry.found.year);
    setFoundMonth((uint8_t) entry.found.month);
    setFoundDay((uint8_t) entry.found.day);
    setFoundHour((uint8_t) entry.found.hour);
    setFoundMinute((uint8_t) entry.found.minute);
    setFoundSecond((uint8_t) entry.found.second);
    setFarLimb(entry.farLimb ? 1 : 0);
    setRate(entry.rate);
    setPositionSeconds(entry.positionSeconds);
}

void TimeRecord::getEntry(time_entry_t *entry) const {
    *entry = time_entry_t();
    entry->method = getMethod();
    entry->body = getBody();
    entry->watch.year = getWatchYear();
    entry->watch.month = getWatchMonth();
    entry->watch.day = getWatchDay();
    entry->watch.hour = getWatchHour();
    entry->watch.minute = getWatchMinute();
    entry->watch.second = getWatchSecond();
    entry->measured = getMeasured();
    entry->indexCorrection = getIndexCorrection();
    entry->placeSource = getPlaceSource();
    entry->placeName = getPlaceName();
    entry->latitude = getLatitude();
    entry->longitude = getLongitude();
    entry->outcome = getOutcome();
    entry->found.year = getFoundYear();
    entry->found.month = getFoundMonth();
    entry->found.day = getFoundDay();
    entry->found.hour = getFoundHour();
    entry->found.minute = getFoundMinute();
    entry->found.second = getFoundSecond();
    entry->farLimb = getFarLimb() != 0;
    entry->rate = getRate();
    entry->positionSeconds = getPositionSeconds();
}


// Files

bool ResultLog::setPlaces() {
    const bool placed = results.setPlace(place) && observations.setPlace(place) && intercepts.setPlace(place);

    if (!placed) {
        LOG_ERROR("ER1401", "The result log has no files at place %u", (unsigned) place + 1);
    }

    return placed;
}

bool ResultLog::begin(const bool startOver) {
    const bool placed = setPlaces();

    if (!placed) {
        return false;
    }

    // A result holds its place in the other two files, so the three start over together, or none does: a file missing
    // or of before a change of layout starts all three over
    const bool missing = results.toStartOver() || observations.toStartOver() || intercepts.toStartOver();
    const bool restart = startOver || missing;

    if (missing) {
        LOG_STATUS("Result log at %s new, or of an earlier layout: its three files started over", results.path());
    }

    const bool resultsOpened = results.open(restart);

    if (!resultsOpened) {
        return false;
    }

    const bool observationsOpened = observations.open(restart);

    if (!observationsOpened) {
        results.close();
        return false;
    }

    const bool interceptsOpened = intercepts.open(restart);

    if (!interceptsOpened) {
        results.close();
        observations.close();
        return false;
    }

    return true;
}

void ResultLog::end() {
    results.close();
    observations.close();
    intercepts.close();
}

bool ResultLog::commit() {
    const bool observationsCommitted = observations.commit();

    if (!observationsCommitted) {
        return false;
    }

    const bool interceptsCommitted = intercepts.commit();

    if (!interceptsCommitted) {
        return false;
    }

    return results.commit();
}

bool ResultLog::exists() {
    return setPlaces() && file_exists(results.path());
}

bool ResultLog::remove() {
    const bool placed = setPlaces();

    if (!placed) {
        return false;
    }

    const char *paths[] = { results.path(), observations.path(), intercepts.path() };
    bool removed = true;

    for (const char *path : paths) {
        const bool present = file_exists(path);
        removed = removed && (!present || unlink(path) == 0);
    }

    return removed;
}

bool ResultLog::copyResult(ResultLog &from, const uint32_t index) {
    static result_observation_t observation;
    result_entry_t entry;
    result_intercept_t intercept;

    const bool fetched = from.results.get(index, &entry);

    if (!fetched) {
        return false;
    }

    const uint32_t firstObservation = observations.getCount();
    const uint32_t firstIntercept = intercepts.getCount();
    bool copied = true;

    for (uint32_t n = 0; n < entry.observationCount && copied; n++) {
        copied = from.observations.get(entry.firstObservation + n, &observation) && observations.append(observation);
    }

    for (uint32_t n = 0; n < entry.interceptCount && copied; n++) {
        copied = from.intercepts.get(entry.firstIntercept + n, &intercept) && intercepts.append(intercept);
    }

    if (!copied) {
        LOG_ERROR("ER1402", "Result %lu of %s: its lines could not be copied to %s", (unsigned long) index,
                  from.results.path(), results.path());
        return false;
    }

    entry.firstObservation = firstObservation;
    entry.firstIntercept = firstIntercept;

    return results.append(entry) && commit();
}

// The same fix from the same sights: what a reader of the log would take for the same entry
static bool same_result(const result_entry_t &a, const result_entry_t &b) {
    const timepoint_t &x = a.earliestObservation;
    const timepoint_t &y = b.earliestObservation;
    const timepoint_t &u = a.fix.fixTime;
    const timepoint_t &v = b.fix.fixTime;

    return x.year == y.year && x.month == y.month && x.day == y.day && x.hour == y.hour && x.minute == y.minute &&
           x.second == y.second && u.year == v.year && u.month == v.month && u.day == v.day && u.hour == v.hour &&
           u.minute == v.minute && u.second == v.second && a.fix.outcome == b.fix.outcome &&
           a.fix.position.latitude == b.fix.position.latitude && a.fix.position.longitude == b.fix.position.longitude &&
           a.observationCount == b.observationCount && a.interceptCount == b.interceptCount;
}

bool ResultLog::lastIs(ResultLog &from, const uint32_t index) {
    result_entry_t last;
    result_entry_t other;
    const uint32_t count = results.getCount();

    return count > 0 && results.get(count - 1, &last) && from.results.get(index, &other) && same_result(last, other);
}

bool spread_result(ResultLog &from) {
    const uint32_t count = from.results.getCount();
    bool spread = count > 0;

    for (uint8_t place = 0; place < RESULT_LOG_PLACES && count > 0; place++) {
        // The flash's history is written only without the card, and then first
        const bool target = place != from.getPlace() && place != RESULT_LOG_FLASH && result_log_reachable(place);

        if (!target) {
            continue;
        }

        ResultLog &to = resultLogs[place];
        const bool opened = to.begin(place == RESULT_LOG_LAST);
        const bool copied = opened && to.copyResult(from, count - 1);

        if (opened) {
            to.end();
        }

        if (!copied) {
            LOG_ERROR("ER1403", "The last result could not be copied to place %u of the result log",
                      (unsigned) place + 1);
        }

        spread = spread && copied;
    }

    return spread;
}

ResultLog &last_result_log() {
    ResultLog &last = resultLogs[RESULT_LOG_LAST];
    return last.exists() ? last : resultLogs[result_log_history()];
}

bool remove_result_logs() {
    bool removed = true;

    for (uint8_t place = 0; place < RESULT_LOG_PLACES; place++) {
        removed = removed && (!result_log_reachable(place) || resultLogs[place].remove());
    }

    return removed;
}

static_assert(RESULT_LOG_PLACES == 5, "One ResultLog per place: RESULT_LOG_CARD_COPIES changed, list them again");

ResultLog resultLogs[RESULT_LOG_PLACES] = {
    ResultLog(0), ResultLog(1), ResultLog(2), ResultLog(3), ResultLog(4),
};


// ************** The time log

static ArchiveFile<TimeRecord> timeLogs[RESULT_LOG_LAST] = {
    ArchiveFile<TimeRecord>(FILE_NAME_TIME_LOG, FILE_TYPE_TIME_LOG),
    ArchiveFile<TimeRecord>(FILE_NAME_TIME_LOG, FILE_TYPE_TIME_LOG),
    ArchiveFile<TimeRecord>(FILE_NAME_TIME_LOG, FILE_TYPE_TIME_LOG),
    ArchiveFile<TimeRecord>(FILE_NAME_TIME_LOG, FILE_TYPE_TIME_LOG),
};

static_assert(RESULT_LOG_LAST == 4, "One time log per place but the last result's: list them again");

ArchiveFile<TimeRecord> &time_log_at(const uint8_t place) {
    return timeLogs[place < RESULT_LOG_LAST ? place : 0];
}

// Opened at its place, made if it is not there; a file of another layout started over, as it holds no time log
static bool open_time_log(const uint8_t place) {
    ArchiveFile<TimeRecord> &log = timeLogs[place];
    const bool placed = log.setPlace(place);

    if (!placed) {
        LOG_ERROR("ER1421", "The time log has no file at place %u", (unsigned) place + 1);
        return false;
    }

    return log.open(log.toStartOver());
}

static bool append_time(const uint8_t place, const time_entry_t &entry) {
    const bool opened = open_time_log(place);
    const bool written = opened && timeLogs[place].append(entry) && timeLogs[place].commit();

    if (opened) {
        timeLogs[place].close();
    }

    if (!written) {
        LOG_ERROR("ER1422", "A time sight could not be written to the time log at place %u", (unsigned) place + 1);
    }

    return written;
}

bool log_time_sight(const time_entry_t &entry) {
    const uint8_t first = result_log_history();
    bool logged = append_time(first, entry);

    // The flash's history is written only without the card, and then first
    for (uint8_t place = 0; place < RESULT_LOG_CARD_COPIES; place++) {
        const bool target = place != first && result_log_reachable(place);
        logged = (!target || append_time(place, entry)) && logged;
    }

    if (logged) {
        LOG_STATUS("Time sight logged: method %u, body %u, outcome %u", (unsigned) entry.method,
                   (unsigned) entry.body, (unsigned) entry.outcome);
    }

    return logged;
}

static bool same_time(const time_entry_t &a, const time_entry_t &b) {
    const timepoint_t &x = a.watch;
    const timepoint_t &y = b.watch;

    return a.method == b.method && a.body == b.body && x.year == y.year && x.month == y.month && x.day == y.day &&
           x.hour == y.hour && x.minute == y.minute && x.second == y.second && a.measured == b.measured &&
           a.outcome == b.outcome && a.latitude == b.latitude && a.longitude == b.longitude;
}

// The flash's lines appended to one copy on the card, both open; the first skipped if it is the copy's last already,
// as after an addition cut short
static bool add_times(ArchiveFile<TimeRecord> &from, ArchiveFile<TimeRecord> &to) {
    time_entry_t entry;
    time_entry_t last;
    const uint32_t count = from.getCount();
    const uint32_t there = to.getCount();
    const bool firstThere = count > 0 && there > 0 && from.get(0, &entry) && to.get(there - 1, &last) &&
                            same_time(entry, last);
    bool added = true;

    for (uint32_t n = firstThere ? 1 : 0; n < count && added; n++) {
        added = from.get(n, &entry) && to.append(entry);
    }

    return added && to.commit();
}

bool add_flash_times_to_card() {
    ArchiveFile<TimeRecord> &flash = timeLogs[RESULT_LOG_FLASH];
    const bool placed = flash.setPlace(RESULT_LOG_FLASH);

    if (!placed || !file_exists(flash.path())) {
        return true;
    }

    const bool opened = flash.open(false);
    bool added = opened;

    for (uint8_t place = 0; place < RESULT_LOG_CARD_COPIES && opened; place++) {
        const bool begun = result_log_reachable(place) && open_time_log(place);
        added = begun && add_times(flash, timeLogs[place]) && added;

        if (begun) {
            timeLogs[place].close();
        }
    }

    if (opened) {
        LOG_STATUS("Time log: %lu lines from the flash added to the card", (unsigned long) flash.getCount());
        flash.close();
    }

    if (!added) {
        LOG_ERROR("ER1423", "Time log: the lines in the flash, %s, not added to every copy on the card", flash.path());
        return false;
    }

    return remove_time_log(RESULT_LOG_FLASH);
}

bool remove_time_log(const uint8_t place) {
    ArchiveFile<TimeRecord> &log = timeLogs[place < RESULT_LOG_LAST ? place : 0];
    const bool placed = place < RESULT_LOG_LAST && log.setPlace(place);

    return placed && (!file_exists(log.path()) || unlink(log.path()) == 0);
}
