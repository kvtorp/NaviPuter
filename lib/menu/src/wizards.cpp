#include "wizards.h"
#include <calculations.h>
#include <positions.h>

#include "stars_calc.h"

bool WizardBase::notifyCharacter(const char c) {
  parent->display();
  return false;
}
void WizardBase::notifyEsc() {
  parent->display();
}
void WizardBase::notifyTab() {
  parent->display();
}
void WizardBase::notifyDel() {
  parent->display();
}
void WizardBase::notifyEnter() {
  parent->display();
}


PointWizard::PointWizard() : WizardBase("") {
  latIn = new LatitudeInput();
  lonIn = new LongitudeInput();

  latIn->setParent(this);
  lonIn->setParent(this);

  state = LATITUDE;
}

void PointWizard::setParent(KeyboardListener *p) {
  parent = p;
  state = LATITUDE;
}


void PointWizard::display() {
  switch (state) {
    case LATITUDE:
      latIn->display();
      state = LONGITUDE;
      break;

    case LONGITUDE:
      lonIn->display();
      state = DONE;
      break;

    case DONE:
      done();
      break;
  }
}

// Origin
void OriginPointWizard::done() {
  position_coords origin;

  origin.latitude = latIn->latitude;
  origin.longitude = lonIn->longitude;
  Positions.setOrigin(origin);

  screen.message.setMessage("Origin set");
  screen.message.setPosition(&Positions.origin.position);
  screen.message.setParent(parent);
  screen.message.display();
}


// Destination
void DestinationPointWizard::done() {
  position_coords destination;

  destination.latitude = latIn->latitude;
  destination.longitude = lonIn->longitude;
  Positions.setDestination(destination);

  screen.message.setMessage("Destination set");
  screen.message.setPosition(&Positions.destination.position);
  screen.message.setParent(parent);
  screen.message.display();
}




void ScalarWizard::setParent(KeyboardListener *p) {
  parent = p;
}

bool ScalarWizard::notifyCharacter(const char c) {
  return (c >= '0' && c <= '9') || c == '.';
}
void ScalarWizard::notifyTab() {
}
void ScalarWizard::notifyDel() {
}
void ScalarWizard::notifyEnter() {
  input = keys.getInputAsDouble();
  done();
}





void CourseWizard::display() {
  keys.setListener(this);
  keys.clearPrompt();

  screen.clearScreen();
  screen.canvas->println("Enter Course");
  screen.update();
}

void CourseWizard::done() {
  input = keys.getInputAsDouble();
  keys.clearPrompt();
  Positions.setCourse(input);

  parent->display();
}


void DistanceWizard::display() {
  keys.setListener(this);
  keys.clearPrompt();

  screen.clearScreen();
  screen.canvas->println("Enter Distance");
  screen.update();
}

void DistanceWizard::done() {
  input = keys.getInputAsDouble();
  keys.clearPrompt();
  Positions.setDistance(input);

  parent->display();
}


void OffsetDistanceWizard::display() {
  keys.setListener(this);
  keys.clearPrompt();

  screen.clearScreen();
  screen.canvas->println("Enter Distance to");
  screen.canvas->println("pass Destination by");
  screen.update();
}

void OffsetDistanceWizard::done() {
  input = keys.getInputAsDouble();
  keys.clearPrompt();
  Positions.setOffsetDistance(input);

  parent->display();
}


void OffsetDirectionWizard::display() {
  keys.setListener(this);
  keys.clearPrompt();

  screen.clearScreen();
  screen.canvas->println("Choose side");
  screen.canvas->println("0: Pass by Starboard");
  screen.canvas->println("1: Pass by Port");
  screen.update();
}

bool OffsetDirectionWizard::notifyCharacter(const char c) {
  switch (c) {
    case '0':
      Positions.setOffsetDirection(1);
      parent->display();
      break;

    case '1':
      Positions.setOffsetDirection(-1);
      parent->display();
      break;
  }

  return false;
}

void OffsetDirectionWizard::notifyEsc() {}

void OffsetDirectionWizard::notifyTab() {}

void OffsetDirectionWizard::notifyDel() {}

void OffsetDirectionWizard::notifyEnter() {}




CourseOffsetCalculationWizard::CourseOffsetCalculationWizard(): WizardBase("Calculate Offset") {
  Positions.clearOffsetDistance();
  Positions.clearOffsetDirection();
}

void CourseOffsetCalculationWizard::display() {
  KeyboardListener *wizard = nullptr;

  if (Positions.origin.provenance == NOT_SET) {
    wizard = new OriginPointWizard();
    wizard->setParent(this);
    wizard->display();
    return;
  }

  if (Positions.destination.provenance == NOT_SET) {
    wizard = new DestinationPointWizard();
    wizard->setParent(this);
    wizard->display();
    return;
  }

  if (Positions.offsetDistance.provenance == NOT_SET) {
    wizard = new OffsetDistanceWizard();
    wizard->setParent(this);
    wizard->display();
    return;
  }

  if (Positions.offsetDirection.provenance == NOT_SET) {
    wizard = new OffsetDirectionWizard();
    wizard->setParent(this);
    wizard->display();
    return;
  }

  wizard = new CourseOffsetCalculation();
  wizard->setParent(this->parent);
  wizard->display();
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
    Serial.println("B1");
    if (timeInput.set) {
      Serial.println("B2");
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







//