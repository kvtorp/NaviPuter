#include "device_ui.h"
#include <device_clock.h>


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
    timeInput.reference = get_now();
    timeInput.open(this);
}


void TimeWizard::resume() {
    if (!timeInput.set) {
        leave();
        return;
    }

    timepoint_t now = get_now();
    now.hour = timeInput.hour();
    now.minute = timeInput.minute();
    now.second = timeInput.second();
    set_now(now);

    char text[MESSAGE_LENGTH];
    format_time(text, sizeof(text), "Time set:", now);

    screen.message.show(parent, text);
}
