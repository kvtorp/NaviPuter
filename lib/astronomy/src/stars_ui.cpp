//
// Created by kvtor on 01/11/2026.
//

#include <stars_base.h>
#include <stars_calc.h>
#include <stars_ui.h>
#include <angles.h>

#include "stars_persistence.h"


void AlmanacBase::setBody(uint8_t b) {
    body = b;
}



void AlmanacBase::display() {
    keys.setListener(this);
    screen.clearScreen();
    screen.canvas->println("Almanac");

    Serial.println("Compute body");
    computeBody();

    screen.update();
}

void AlmanacBase::computeBody() {
    almanac_t observation;

    step0_set_time_body(&observation, get_now(), body, { .x = 0, .y = 0, .z = 0 });

    for (int i = 0; i < calculate_sky_position.length; i++) {
        calculate_sky_position.bullets[i](&observation);
        if (observation.state == almanac_t::ERROR) {
            Serial.println("Error calculating position");
            screen.canvas->println("Error calculating position");
            return;
        }
    }

    if (observation.state != almanac_t::COMPLETE) {
        Serial.println("State machine stuck");
        screen.canvas->println("State machine stuck");
        return;
    }

    serial_dump_observation(observation);

    double latitude = rad2deg(asin(observation.step10.directionOfDate.z));
    double longitude = rad2deg(atan2(observation.step10.directionOfDate.y, observation.step10.directionOfDate.x));

    if (longitude < 0) {
        longitude += 360;
    }

    screen.canvas->println(starNames.getName(body).buffer);

    int degrees, hours, minutes;
    double seconds;

    longitude = longitude / 15;
    hours = int(longitude);
    longitude = longitude - hours;
    longitude = longitude * 60;
    minutes = int(longitude);
    longitude = longitude - minutes;
    seconds = longitude * 60;

    screen.canvas->print(hours);
    screen.canvas->print("h ");
    screen.canvas->print(minutes);
    screen.canvas->print(" ");
    screen.canvas->println(seconds);

    degrees = int(latitude);
    latitude = abs(latitude) - abs(degrees);
    latitude = latitude * 60;
    minutes = int(latitude);
    latitude = latitude - minutes;
    seconds = latitude * 60;

    screen.canvas->print(degrees);
    screen.canvas->print("d ");
    screen.canvas->print(minutes);
    screen.canvas->print(" ");
    screen.canvas->println(seconds);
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

void BodyChooser::display() {
    input = {};
    found = BodyIndex.lookup(input);
    keys.setListener(this);
    keys.clearPrompt();
    draw();
}

bool BodyChooser::notifyCharacter(char c) {
    if (input.length >= FILE_STRING_LENGTH || !Index::isLegalCharacter(c)) {
        return false;
    }

    input.buffer[input.length] = Index::getIndexEdge(c);
    input.length++;
    found = BodyIndex.lookup(input);
    draw();

    return true;
}

void BodyChooser::draw() {
    screen.clearScreen();
    if (found.count == 0) {
        screen.canvas->println("No matches");
    }
    for (int i = 0; i < found.count; i++) {
        screen.canvas->println(starNames.getName(found.results[i]).buffer);
    }
    screen.update();
}

void BodyChooser::notifyEsc() {
    keys.clearPrompt();
    parent->display();
}

void BodyChooser::notifyTab() {
    // Spool forward to the first vertex with a number of edges different from one
    // Autocompletes either to what is being written, or to the first choice of letter
    // Eg V - tab gives VE as VEnus and VEga are the two options
    file_string in;

    for (int i = 0; i < FILE_STRING_LENGTH && keys.buffer[i] != 0; i++) {
        in.buffer[i] = keys.buffer[i];
    }

    BodyIndex.autocomplete(&in);

    for (int i = 0; i <= FILE_STRING_LENGTH; i++) {
        keys.buffer[i] = in.buffer[i];
    }

    keys.length = strlen(keys.buffer);

    input = {};

    for (int i = 0; i < FILE_STRING_LENGTH && in.buffer[i] != 0; i++) {
        if (Index::isLegalCharacter(in.buffer[i])) {
            input.buffer[input.length] = Index::getIndexEdge(in.buffer[i]);
            input.length++;
        }
    }

    found = BodyIndex.lookup(input);

    draw();
    keys.prompt();
}

void BodyChooser::notifyDel() {
    input.length--;
    found = BodyIndex.lookup(input);
    draw();
}

void BodyChooser::notifyEnter() {
    if (found.count == 0) {
        return;
    }

    almanac.setParent(this->parent);
    almanac.setBody(found.results[0]);
    almanac.display();
    keys.clearPrompt();
    keys.prompt();
}


AlmanacBase almanac = AlmanacBase();