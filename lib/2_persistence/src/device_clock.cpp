#include "device_clock.h"
#include "persistence.h"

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
