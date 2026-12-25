#include <navigation_values.h>
#include <calculations.h>
#include <waypoints_ui.h>
#include <lights_ui.h>
#include <nearby_ui.h>
#include <routes_ui.h>
#include <device_ui.h>
#include <stars_ui.h>
#include <file_check.h>
#include "menus.h"
#include "splash.h"



// The colour of what must be seen, yellow, as a call to the user is: red by its brightness at night
static constexpr uint16_t MARK_COLOUR = TFT_YELLOW;

void MainMenu::enter() {
    MenuBase::enter();

    const bool flashLost = !flash_mounted();
    if (!flashLost && !files_marked()) {
        return;
    }

    screen.println("");
    screen.canvas->setTextColor(MARK_COLOUR, TFT_BLACK);
    screen.print(flashLost ? "! Flash does not mount" : "! Files: repair needed");
    screen.canvas->setTextColor(TFT_WHITE, TFT_BLACK);
    screen.update();
}

void Welcome::showDamage() {
    screen.restoreLayout();
    screen.clearScreen();

    // A flash that does not mount is left as it is: only the navigator formats it
    if (!flash_mounted()) {
        screen.println("Flash does not mount");
        screen.println("Left as it is");
        screen.println("");
        screen.println("To make it again from");
        screen.println("the card: Device >");
        screen.println("Maintenance > Format");
        screen.print("Any key: on to menu");
        screen.update();
        return;
    }

    screen.println("Files: damage recorded");
    screen.println(copies_damaged() ? "Data copies marked" : "Own file copies marked");
    screen.println("");
    screen.println("Enter: File check, and");
    screen.println("repair what it finds");
    screen.println("");
    screen.print("Other key: on to menu");
    screen.update();
}

// The splash image, on the whole display; a word of damage instead, when some is recorded
void Welcome::enter() {
    damageShown = files_marked() || !flash_mounted();

    if (damageShown) {
        LOG_STATUS("Damage to the files recorded: File check offered at the way in");
        showDamage();
        return;
    }

    screen.clearFullScreen();
    screen.canvas->pushImage(0, 0, SPLASH_WIDTH, SPLASH_HEIGHT, SPLASH_PIXELS);
    screen.updateFullScreen();
}

// Any key starts, as it is no view to read but the way in; but - and =, the backlight, which stay
bool Welcome::notifyCharacter(const char c) {
    const int32_t step = c == '=' ? 1 : c == '-' ? -1 : 0;

    if (step == 0) {
        leaveView();
        return false;
    }

    step_backlight(step);
    return false;
}

// The splash shown again in the new colours
void Welcome::notifyEsc() {
    set_night_mode(!screen.isNight());
    enter();
}

void Welcome::notifyEnter() {
    if (damageShown && flash_mounted()) {
        screen.restoreLayout();
        fileCheck->open(mainMenu);
        return;
    }

    leaveView();
}

void Welcome::leaveView() {
    screen.restoreLayout();
    mainMenu->open(this);
}


Page *getRootMenu() {
    MenuBase *mainMenu = new MainMenu();

    MenuBase *positions = mainMenu->add(new MenuBase("Positions"));

    MenuBase *origin = positions->add(new MenuBase("Origin"));
    Page *originWizard = origin->add(new OriginPointWizard());
    Page *originFromFix = origin->add(new PlaceFromFix("From last fix", true));
    Page *originFromWaypoint = origin->add(new FindWaypoint("From waypoint", FIND_ORIGIN));
    origin->add(new DisplayOrigin());
    origin->add(new ClearOrigin());
    origin->add(new NearbyPlaces(true));

    MenuBase *destination = positions->add(new MenuBase("Destination"));
    Page *destinationWizard = destination->add(new DestinationPointWizard());
    Page *destinationFromFix = destination->add(new PlaceFromFix("From last fix", false));
    Page *destinationFromWaypoint = destination->add(new FindWaypoint("From waypoint", FIND_DESTINATION));

    // When a calculation finds a place missing: the same three ways to set it, the same pages
    PlaceStep *originStep = new PlaceStep("No origin set", true);
    originStep->add(originWizard);
    originStep->add(originFromFix);
    originStep->add(originFromWaypoint);
    PlaceStep *destinationStep = new PlaceStep("No destination set", false);
    destinationStep->add(destinationWizard);
    destinationStep->add(destinationFromFix);
    destinationStep->add(destinationFromWaypoint);
    destination->add(new DisplayDestination());
    destination->add(new ClearDestination());
    destination->add(new NearbyPlaces(false));

    MenuBase *course = positions->add(new MenuBase("Course/Speed"));
    Page *courseWizard = course->add(new CourseWizard());
    course->add(new DisplayCourse());
    course->add(new ClearCourse());
    course->add(new SpeedWizard());
    course->add(new DisplaySpeed());
    course->add(new ClearSpeed());

    MenuBase *distance = positions->add(new MenuBase("Distance"));
    Page *distanceWizard = distance->add(new DistanceWizard());
    distance->add(new DisplayDistance());
    distance->add(new ClearDistance());

    // Duration has its screens, and waits for its menu: DurationWizard, DisplayDuration, ClearDuration

    MenuBase *waypointsMenu = positions->add(new MenuBase("Waypoints"));
    waypointsMenu->add(new FindWaypoint());
    waypointsMenu->add(new NewWaypoint());
    waypointsMenu->add(new SavePositionWaypoint("Save the fix", true));
    waypointsMenu->add(new SavePositionWaypoint("Save the origin", false));
    waypointsMenu->add(new FindLight());
    waypointsMenu->add(new IdentifyLight());

    MenuBase *odometer = positions->add(new MenuBase("Odometer"));
    odometer->add(new DisplayOdometer());
    odometer->add(new ClearOdometer());
    odometer->add(new TravelToDestination());

    MenuBase *routes = positions->add(new MenuBase("Routes"));
    RouteView *routeView = new RouteView();
    routes->add(new RouteList(routeView));
    routes->add(new NewRoute(routeView));
    routes->add(new CurrentLeg());

    MenuBase *loxo = mainMenu->add(new MenuBase("Loxo Calcs"));
    loxo->add(new LoxoDistanceWizard(originStep, destinationStep));
    loxo->add(new LoxoDestinationWizard(originStep, courseWizard, distanceWizard));
    loxo->add(new CourseOffsetCalculationWizard(originStep, destinationStep));
    loxo->add(new GreatCircleWizard(originStep, destinationStep));

    MenuBase *ortho = mainMenu->add(new MenuBase("Ortho"));
    MenuBase *almanacMenu = ortho->add(new MenuBase("Almanac"));
    almanacMenu->add(new DateWizard());
    almanacMenu->add(new TimeWizard());
    almanacMenu->add(new DisplayDate());
    almanacMenu->add(new DisplayTime());
    almanacMenu->add(new AlmanacChooser());
    almanacMenu->add(new DayAlmanacView());
    // Before the observations, as the work goes: plan, then shoot
    MenuBase *plan = ortho->add(new MenuBase("Plan"));
    plan->add(new PlanWizard());
    plan->add(new ShowPlan());
    plan->add(new ExecutePlan());
    plan->add(new SkyList());
    plan->add(new SkyPlanisphere());
    plan->add(new ClearPlan());
    // Without a position: the sky of every twilight of the date
    plan->add(new TwilightSky());
    MenuBase *observations = ortho->add(new MenuBase("Observations"));
    observations->add(new ObservationWizard());
    observations->add(new ListObservations());
    observations->add(new CalculateIntercepts());
    observations->add(new ClearObservations());
    observations->add(new ResetObservations());
    observations->add(new PlotResult());
    // Without a position, from two sights and which was on the left
    observations->add(new TwoSightFix());
    // Ways to find the time from the sky
    MenuBase *timeMenu = ortho->add(new MenuBase("Time"));
    timeMenu->add(new EclipseList());
    // The lunar distances as the sights go: plan, then shoot; or one at once
    timeMenu->add(new LunarPlanView());
    timeMenu->add(new LunarExecute());
    timeMenu->add(new LunarDistanceWizard());
    MenuBase *settings = ortho->add(new MenuBase("Settings"));
    settings->add(new HeightOfEyeWizard());
    settings->add(new IndexErrorWizard());
    settings->add(new ShapeRatioWizard());
    settings->add(new PlanViewChoice());

    // Maintenance is to have refreshing the copies as well
    MenuBase *device = mainMenu->add(new MenuBase("Device"));
    MenuBase *health = device->add(new MenuBase("Health"));
    health->add(new HealthScreen());
    health->add(new SelfTest());
    Page *fileCheck = health->add(new FileCheck());
    health->add(new BackgroundCheck());
    health->add(new FileRepair());
    MenuBase *maintenance = device->add(new MenuBase("Maintenance"));
    maintenance->add(new VitalsScreen());
    maintenance->add(new LoggingChoice());
    maintenance->add(new FlashSpanWizard());
    maintenance->add(new CompactWaypoints());
    maintenance->add(new FormatFlash());
    // A plain place until the menu redesign
    device->add(new NightChoice());

    return new Welcome(mainMenu, fileCheck);
}
