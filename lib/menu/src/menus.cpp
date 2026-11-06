#include <wizards.h>
#include <calculations.h>
#include <stars_ui.h>
#include "menus.h"





// **************  Welcome

void Welcome::setParent(KeyboardListener *p) {
  parent = this;
}

void Welcome::display() {
  keys.setListener(this);

  screen.clearScreen();
  keys.clearPrompt();

  screen.canvas->println("Loxodromic");
  screen.canvas->println("Press any key");

  screen.update();
}

bool Welcome::notifyCharacter(const char c) {
  goToMain();
  return false;
}

void Welcome::notifyEsc() {
  goToMain();
}

void Welcome::notifyTab() {
  goToMain();
}

void Welcome::notifyDel() {
  goToMain();
}

void Welcome::notifyEnter() {
  goToMain();
}

void Welcome::goToMain() {
  subMenus[0]->display();
}



KeyboardListener* getRootMenu() {
  KeyboardListener *result = new Welcome();
  result->setParent(result);

  KeyboardListener *mainMenu = result->addSubMenu(new MenuBase("Main"));

  KeyboardListener *positions = mainMenu->addSubMenu(new MenuBase("Positions"));

  KeyboardListener *origin = positions->addSubMenu(new MenuBase("Origin"));
  origin->addSubMenu(new OriginPointWizard());
  origin->addSubMenu(new DisplayOrigin());
  origin->addSubMenu(new ClearOrigin());

  KeyboardListener *destination = positions->addSubMenu(new MenuBase("Destination"));
  destination->addSubMenu(new DestinationPointWizard());
  destination->addSubMenu(new DisplayDestination());
  destination->addSubMenu(new ClearDestination());

  KeyboardListener *course = positions->addSubMenu(new MenuBase("Course"));

  course->addSubMenu(new CourseWizard());
  course->addSubMenu(new DisplayCourse());
  course->addSubMenu(new ClearCourse());

  KeyboardListener *distance = positions->addSubMenu(new MenuBase("Distance"));
  distance->addSubMenu(new DistanceWizard());
  distance->addSubMenu(new DisplayDistance());
  distance->addSubMenu(new ClearDistance());

  KeyboardListener *odometer = positions->addSubMenu(new MenuBase("Odometer"));

  KeyboardListener *loxo = mainMenu->addSubMenu(new MenuBase("Loxo Calcs"));
  loxo->addSubMenu(new LoxoDistanceCalculation());
  loxo->addSubMenu(new LoxoDestinationCalculation());
  loxo->addSubMenu(new CourseOffsetCalculationWizard());

  KeyboardListener *ortho = mainMenu->addSubMenu(new MenuBase("Ortho"));
  KeyboardListener *time = ortho->addSubMenu(new MenuBase("Time"));
  time->addSubMenu(new DateWizard());
  time->addSubMenu(new TimeWizard());
  time->addSubMenu(new DisplayDate());
  time->addSubMenu(new DisplayTime());

  KeyboardListener *almanac = ortho->addSubMenu(new MenuBase("Almanac"));
  almanac->addSubMenu(new AlmanacBase(0));
  almanac->addSubMenu(new AlmanacBase(1));
  almanac->addSubMenu(new AlmanacBase(4));
  almanac->addSubMenu(new AlmanacBase(5));
  almanac->addSubMenu(new AlmanacBase(6));
  almanac->addSubMenu(new AlmanacBase(7));

  KeyboardListener *device = mainMenu->addSubMenu(new MenuBase("Device"));
  device->addSubMenu(new CheckStarFiles());

  return result;
}
