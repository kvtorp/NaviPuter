#include "device_ui.h"
#include <device_clock.h>
#include <calendar.h>


// The date and time as the messages show them
static void format_date(char *text, const size_t size, const char *label, const timepoint_t &time) {
    snprintf(text, size, "%s\n%lu-%02lu-%02lu %s", label, (unsigned long) time.year, (unsigned long) time.month,
             (unsigned long) time.day, weekday_name(time.year, time.month, time.day));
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


uint8_t NowValue::describe() {
    const timepoint_t now = get_now();
    screen.println("Now, as set, UTC");
    screen.printf("%lu-%02lu-%02lu %s\n", (unsigned long) now.year, (unsigned long) now.month, (unsigned long) now.day,
                  weekday_name(now.year, now.month, now.day));
    screen.printf("%02lu:%02lu:%02lu\n", (unsigned long) now.hour, (unsigned long) now.minute,
                  (unsigned long) now.second);
    return 3;
}


void DateWizard::enter() {
    dateInput.reference = get_now();
    dateInput.open(this);
}


void DateWizard::resume() {
    if (!dateInput.set) {
        leave();
        return;
    }

    timepoint_t now = get_now();
    now.year = dateInput.year();
    now.month = dateInput.month();
    now.day = dateInput.day();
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

    // Past midnight, as 25:10: the days after
    now.day += timeInput.days();
    normalise_date(&now.year, &now.month, &now.day);
    set_now(now);

    char text[MESSAGE_LENGTH];
    format_time(text, sizeof(text), "Time set:", now);

    // Carried past midnight: the date with it
    if (timeInput.days() > 0) {
        char date[32];
        format_date(date, sizeof(date), "", now);
        strncat(text, date, sizeof(text) - strlen(text) - 1);
    }

    screen.message.show(parent, text);
}
