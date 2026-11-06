//
// Created by kvtor on 01/11/2026.
//

#include <stars_base.h>
#include <stars_calc.h>
#include <stars_ui.h>
#include <angles.h>




const char *AlmanacBase::getBodyname(uint8_t b) {
    const char * bodies[] = {
        "Sol",
        "Venus",
        "BEAM",
        "Earth",
        "Moon",
        "Mars",
        "Jupiter",
        "Saturn"
    };

    return bodies[b];
}


AlmanacBase::AlmanacBase(uint8_t b) : CalculationBase(getBodyname(b)) {
    body = b;
}

void AlmanacBase::display() {
    keys.setListener(this);
    screen.clearScreen();
    screen.canvas->println("Almanac");

    Serial.println("Compute body");
    compute_body();

    screen.update();
}

void AlmanacBase::compute_body() {
    observation_t observation;

    Serial.println("Step 0");
    step0_set_time_body(&observation, get_now(), body);

    for (int i = 0; i < calculate_sky_position.length; i++) {
    Serial.println(R"(Step )" + i);
        calculate_sky_position.bullets[i](&observation);
        if (observation.state == observation.ERROR) {
            Serial.println("Error calculating position");
            screen.canvas->println("Error calculating position");
            return;
        }
    }

    if (observation.state != observation.COMPLETE) {
        Serial.println("State machine stuck");
        screen.canvas->println("State machine stuck");
        return;
    }

    Serial.println("Steps stepped");
    Serial.println("Preparing output");
    Serial.println("O0");

    double latitude = rad2deg(asin(observation.step6.direction.z));
    Serial.println("O1");
    double longitude = rad2deg(atan2(observation.step6.direction.y, observation.step6.direction.x));

    if (longitude < 0) {
    Serial.println("O2");
        longitude+= 360;
    }

    int degrees, hours, minutes;
    double seconds;

    Serial.println("O3");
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

    Serial.println("O4");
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

