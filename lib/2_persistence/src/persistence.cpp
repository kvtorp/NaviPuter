//
// Created by kvtor on 05/11/2026.
//

#include "persistence.h"

PersistenceRecord Persistence = PersistenceRecord();

static timepoint_t now;

static void save_now() {
    Persistence.setYear(now.year);
    Persistence.setMonth(now.month);
    Persistence.setDay(now.day);
    Persistence.setHour(now.hour);
    Persistence.setMinute(now.minute);
    Persistence.setSecond(now.second);

    Persistence.saveRecord();
}

void set_now(timepoint_t n) {
    now = n;
    save_now();
}

timepoint_t get_now() {
    return now;
}

void load_now() {
    if (Persistence.getState() != RecordState::Synced) {
        return;
    }

    now.year = Persistence.getYear();
    now.month = Persistence.getMonth();
    now.day = Persistence.getDay();
    now.hour = Persistence.getHour();
    now.minute = Persistence.getMinute();
    now.second = Persistence.getSecond();
}

// A new record with the defaults, not yet saved. All zero is the rest: no positions, nothing set
static void set_defaults() {
    Persistence.reset();
    Persistence.setYear(0);
    Persistence.setHeightOfEye(0);
    Persistence.setShapeRatioThreshold(DEFAULT_SHAPE_RATIO_THRESHOLD);
}

void setup_persistence() {
    PersistenceHeader header = PersistenceHeader();

    LOG_STATUS("Persistence setup");

    int fileDescriptor = access(PERSISTENCE_FILE, F_OK) == 0
        ? open(PERSISTENCE_FILE, O_RDWR)                          // known to exist
        : open(PERSISTENCE_FILE, O_RDWR | O_CREAT | O_EXCL);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0123", "Failed to open persistence file for RW");
        // Kept in memory only, so that the values can still be used until a restart
        set_defaults();
        return;
    }

    header.setFileDescriptor(fileDescriptor);
    Persistence.setFileDescriptor(fileDescriptor);
    header.read();
    Persistence.readAt(0);

    if (header.getState() != RecordState::Synced || Persistence.getState() != RecordState::Synced) {
        header.reset();
        header.setFileType();
        header.setVersion();
        header.saveHeader();

        set_defaults();
        Persistence.saveRecord();
    }

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0124", "Persistence header not OK");
    }
    if (Persistence.getState() != RecordState::Synced) {
        LOG_ERROR("ER0125", "Persistence record not OK");
    }
}

bool save_persistence() {
    Persistence.saveRecord();

    if (Persistence.getState() != RecordState::Synced) {
        LOG_ERROR("ER0126", "Persistence record could not be saved, the change is lost on restart");
        return false;
    }

    return true;
}
