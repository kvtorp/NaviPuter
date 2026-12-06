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


// Files

bool ResultLog::begin() {
    // A result holds its place in the other two files, so the three start over together, or none does: a file missing
    // or of before a change of layout starts all three over
    const bool startOver = results.toStartOver() || observations.toStartOver() || intercepts.toStartOver();

    if (startOver) {
        LOG_STATUS("Result log new, or of an earlier layout: its three files started over");
    }

    const bool resultsOpened = results.open(startOver);

    if (!resultsOpened) {
        return false;
    }

    const bool observationsOpened = observations.open(startOver);

    if (!observationsOpened) {
        results.close();
        return false;
    }

    const bool interceptsOpened = intercepts.open(startOver);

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

ResultLog resultLog = ResultLog();
