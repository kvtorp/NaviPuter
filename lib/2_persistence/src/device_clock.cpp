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


void DisplayDate::display() {
    screen.message.setMessage("Date:");
    screen.message.setDate(get_now());

    screen.message.setParent(this->parent);
    screen.message.display();
}


void DisplayTime::display() {
    screen.message.setMessage("Time:");
    screen.message.setTime(get_now());

    screen.message.setParent(this->parent);
    screen.message.display();
}


void DateWizard::setParent(KeyboardListener *p) {
    parent = p;
    state = DATE;
}


void DateWizard::display() {
    switch (state) {
    case DATE:
        dateInput.setParent(this);
        dateInput.display();
        state = DONE;
        break;

    case DONE:
        if (dateInput.set) {
            timepoint_t now = get_now();
            now.year = dateInput.year;
            now.month = dateInput.month;
            now.day = dateInput.day;
            set_now(now);
            screen.message.setDate(now);
            screen.message.setMessage("Date set:");
            screen.message.setParent(parent);
            state = DATE;
            screen.message.display();
        } else {
            state = DATE;
            parent->display();
        }
        break;
    }
}


void TimeWizard::setParent(KeyboardListener *p) {
    parent = p;
    state = TIME;
}


void TimeWizard::display() {
    switch (state) {
    case TIME:
        timeInput.setParent(this);
        timeInput.display();
        state = DONE;
        break;

    case DONE:
        if (timeInput.set) {
            timepoint_t now = get_now();
            now.hour = timeInput.hours;
            now.minute = timeInput.minutes;
            now.second = timeInput.seconds;
            set_now(now);
            screen.message.setTime(now);
            screen.message.setMessage("Time set:");
            screen.message.setParent(parent);
            state = TIME;
            screen.message.display();
        } else {
            state = TIME;
            parent->display();
        }
        break;
    }
}
