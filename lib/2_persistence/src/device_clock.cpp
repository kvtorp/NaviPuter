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


// The date and time as the messages show them
static void format_date(char *text, const size_t size, const char *label, const timepoint_t &time) {
    snprintf(text, size, "%s\n%lu-%02lu-%02lu", label, (unsigned long) time.year, (unsigned long) time.month,
             (unsigned long) time.day);
}

static void format_time(char *text, const size_t size, const char *label, const timepoint_t &time) {
    snprintf(text, size, "%s\n%02lu:%02lu:%02lu", label, (unsigned long) time.hour, (unsigned long) time.minute,
             (unsigned long) time.second);
}


void DisplayDate::enter() {
    char text[MESSAGE_LENGTH];
    format_date(text, sizeof(text), "Date:", get_now());

    screen.message.show(parent, text);
}


void DisplayTime::enter() {
    char text[MESSAGE_LENGTH];
    format_time(text, sizeof(text), "Time:", get_now());

    screen.message.show(parent, text);
}


void DateWizard::enter() {
    dateInput.open(this);
}


void DateWizard::resume() {
    if (!dateInput.set) {
        leave();
        return;
    }

    timepoint_t now = get_now();
    now.year = dateInput.first;
    now.month = dateInput.second;
    now.day = dateInput.third;
    set_now(now);

    char text[MESSAGE_LENGTH];
    format_date(text, sizeof(text), "Date set:", now);

    screen.message.show(parent, text);
}


void TimeWizard::enter() {
    timeInput.open(this);
}


void TimeWizard::resume() {
    if (!timeInput.set) {
        leave();
        return;
    }

    timepoint_t now = get_now();
    now.hour = timeInput.first;
    now.minute = timeInput.second;
    now.second = timeInput.third;
    set_now(now);

    char text[MESSAGE_LENGTH];
    format_time(text, sizeof(text), "Time set:", now);

    screen.message.show(parent, text);
}
