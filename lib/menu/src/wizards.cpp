#include "wizards.h"
#include <calculations.h>
#include <positions.h>
#include <persistence.h>
#include <logging.h>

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


PointWizard::PointWizard(const char *n) : WizardBase(n) {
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


// Settings

// Shows the outcome of a setting, and goes back to the parent
static void show_setting(KeyboardListener *parent, const char *message) {
  screen.message.setMessage(message);
  screen.message.setPosition(nullptr);
  screen.message.setParent(parent);
  screen.message.display();
}

// Saves the record a setter has changed; false if the persistence file is not available
static bool save_setting() {
  if (Persistence.getState() != RecordState::Synced) {
    LOG_ERROR("ER0601", "Persistence record not available, setting not saved");
    return false;
  }

  Persistence.saveRecord();

  if (Persistence.getState() != RecordState::Synced) {
    LOG_ERROR("ER0602", "Persistence record could not be saved, setting lost on restart");
    return false;
  }

  return true;
}

void HeightOfEyeWizard::display() {
  keys.setListener(this);
  keys.clearPrompt();

  screen.clearScreen();
  screen.canvas->println("Height of eye, m");
  screen.canvas->printf("Now %.1f m\n", Persistence.getHeightOfEye());
  screen.canvas->println("For new observations");
  screen.update();
}

void HeightOfEyeWizard::done() {
  keys.clearPrompt();

  // The range the sight reduction accepts
  if (!(input >= 0 && input < 20000)) {
    show_setting(parent, "Not a height of eye\n0 to 20000 m");
    return;
  }

  Persistence.setHeightOfEye(input);
  LOG_STATUS("Height of eye set to %.2f m", input);

  const bool saved = save_setting();
  show_setting(parent, saved ? "Height of eye set" : "Height of eye\nnot saved");
}

void ShapeRatioWizard::display() {
  keys.setListener(this);
  keys.clearPrompt();

  screen.clearScreen();
  screen.canvas->println("Shape ratio threshold");
  screen.canvas->printf("Now %.2f, default %.1f\n", Persistence.getShapeRatioThreshold(),
                        DEFAULT_SHAPE_RATIO_THRESHOLD);
  screen.canvas->println("CEP75/CEP50 above it:");
  screen.canvas->println("heavy tail");
  screen.update();
}

void ShapeRatioWizard::done() {
  keys.clearPrompt();

  // CEP75 is never below CEP50, so a threshold below 1 would call every fix heavy tailed
  if (!(input >= 1 && input <= 10)) {
    show_setting(parent, "Not a shape ratio\n1 to 10");
    return;
  }

  Persistence.setShapeRatioThreshold(input);
  LOG_STATUS("Shape ratio threshold set to %.3f", input);

  const bool saved = save_setting();
  show_setting(parent, saved ? "Shape ratio set" : "Shape ratio\nnot saved");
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







//