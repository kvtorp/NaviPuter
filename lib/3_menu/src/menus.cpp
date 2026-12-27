#include <navigation_values.h>
#include <calculations.h>
#include <waypoints_ui.h>
#include <lights_ui.h>
#include <nearby_ui.h>
#include <routes_ui.h>
#include <compass_ui.h>
#include <device_ui.h>
#include <stars_ui.h>
#include <file_check.h>
#include <device_clock.h>
#include <persistence.h>
#include <places.h>
#include <angles.h>
#include <headings.h>
#include "menus.h"
#include "splash.h"



// The colour of what must be seen, yellow, as a call to the user is: red by its brightness at night
static constexpr uint16_t MARK_COLOUR = TFT_YELLOW;

// The start page's top lines: the warning, in the colour of what must be seen, or Now and the last fix
void MainMenu::printStatus() {
    const bool flashLost = !flash_mounted();

    if (flashLost || files_marked()) {
        screen.canvas->setTextColor(MARK_COLOUR, TFT_BLACK);
        screen.println(flashLost ? "! Flash does not" : "! Files: repair");
        screen.println(flashLost ? "mount: Device >" : "needed: Device >");
        screen.println(flashLost ? "Maint. > Format" : "Health > File check");
        screen.canvas->setTextColor(TFT_WHITE, TFT_BLACK);
        return;
    }

    // Now is set by the navigator, not a running clock: the line says what was set, the year on Now's own page
    const timepoint_t now = get_now();
    screen.printf("Now %02lu-%02lu %02lu:%02lu\n", (unsigned long) now.month, (unsigned long) now.day,
                  (unsigned long) now.hour, (unsigned long) now.minute);

    const position_p fix = places.fix();
    char position[32] = "";

    if (fix.provenance != NOT_SET) {
        format_position_line(position, sizeof(position), fix.position);
    }

    screen.println(fix.provenance == NOT_SET ? "No fix" : fix.provenance == CALCULATED ? "Fix, NOT converged" : "Fix");
    screen.println(position);
}

void MainMenu::enter() {
    screen.clearScreen();
    printStatus();

    // The passage, where any of it is set
    const scalar_p course = Persistence.getCourse();
    const scalar_p speed = Persistence.getSpeed();
    char line[48] = "";
    size_t length = 0;

    if (course.provenance != NOT_SET) {
        char bearing[24];
        format_heading(bearing, sizeof(bearing), course.value, places.origin());
        const int written = snprintf(line, sizeof(line), "%s ", bearing);
        length = written > 0 && (size_t) written < sizeof(line) ? (size_t) written : 0;
    }

    if (speed.provenance != NOT_SET) {
        snprintf(line + length, sizeof(line) - length, "%.1f kn", speed.value);
    }

    screen.println(line);

    // The choices, a row of keys a line
    for (uint32_t row = 0; row * 3 < entryCount; row++) {
        char choices[48] = "";
        size_t used = 0;

        for (uint32_t n = row * 3; n < row * 3 + 3 && n < entryCount && used < sizeof(choices) - 1; n++) {
            const int written = snprintf(choices + used, sizeof(choices) - used, "%s%c %s", used == 0 ? "" : " ",
                                         choice_key(n), labels[n]);
            used += written > 0 ? (size_t) written : 0;
        }

        screen.println(choices);
    }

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


/*
 * The help Opt shows (the user, 2026-12-25), a screen each, about 20 characters a line: the keys a page does not say,
 * and what a setting is for. The silent features are told here (q, X, Tab, the Moon first and last)
 */
static const char *const HELP_START =
    "Keys in a block:\n1 2 3 / Q W E / A S\nEsc: back a page\nOpt: help, where ?\nis shown, else the\n"
    "splash; Esc there:\nnight mode";
static const char *const HELP_EXECUTE =
    "The plan's bodies,\nin the plan's order\nX skips a body\nPlanisphere: Q zooms\nto a slice, W whole\n"
    "List or chart: Plan\ndisplay, Settings";
static const char *const HELP_PLAN =
    "A round of sights,\nplanned by body\nThe Moon first and\nlast: the two agree\nonly if the watch\nis right";
static const char *const HELP_PLANISPHERE =
    "The sky at the plan\nQ zooms to a slice\nW the whole sky\nArrows , . ; / mark\nthe next body\nNorth always up";
static const char *const HELP_TWO_SIGHT =
    "No position needed\nThe 2 latest sights\nFacing between the\nbodies: which was\non your left\nA rough fix, no\nrings";
static const char *const HELP_LIGHT_SEEN =
    "A light by what is\nseen: kind, flashes\nin a group, colour,\nperiod. Tab at each\ngroup's start times\n"
    "the period. Nearest\nfirst, then near";
static const char *const HELP_SHAPE_RATIO =
    "CEP75/CEP50 limit:\nabove, HEAVY TAIL;\nat or under it,\nCONSISTENT. Normal\nscatter 1.41-1.71\n"
    "Default 2.0, to set\nfrom real sights";
static const char *const HELP_PLAN_DISPLAY =
    "How Execute shows\nthe plan: a list,\nor the planisphere\nA plan without a\ntime: always a list";
static const char *const HELP_HEADINGS =
    "Headings shown and\ntyped true, magnetic\nby the variation\nwhere they start, or\ncompass, by the\n"
    "deviation too. Kept\ntrue inside";
static const char *const HELP_VARIATION =
    "Your own variation\nfrom the chart's\nrose, for a charted\nanomaly: used within\nits radius, the\n"
    "model's elsewhere\nW: automatic again";
static const char *const HELP_WEB =
    "NaviView in a\nbrowser: restarts\ninto it. Join the\nWiFi shown, open\nthe address. Esc\n"
    "turns WiFi off and\nrestarts again";
static const char *const HELP_DEVIATION =
    "The deviation at a\ncompass heading, by\ndefault the course\nas the compass would\nsteer it, and the\n"
    "heading magnetic\nand true";
static const char *const HELP_CURVE =
    "Dev = A + B sin h +\nC cos h + D sin 2h +\nE cos 2h, h compass,\nfitted to the log's\nobservations in use.\n"
    "rms: how well";
static const char *const HELP_STEER =
    "Choose a low body,\nsteer it dead ahead,\ntype the time then\nand the compass. Its\nazimuth less the\n"
    "variation and the\ncompass: deviation";
static const char *const HELP_PLACE =
    "Where calculations\nstart, or go to\n1 Type it  2 From\nthe fix  3 From a\nwaypoint  Q Nearby\n"
    "W Clear: asks, and\n0 clears";
static const char *const HELP_SCALAR =
    "1 Set: type it\nW Clear: asks, and\n0 clears\nCalculations set\nit too: shown as\ncalculated";
static const char *const HELP_ODOMETER =
    "Distance travelled\n1 Travel: origin to\ndestination added,\nthe destination the\norigin now\n"
    "W Clear: asks, and\n0 clears";

static const char *const HELP_WATCH_RATE =
    "The watch's error at\nthe lunar distances'\ntimes found, a line\nfitted: its rate\nWatch ahead: +";

static const char *const HELP_NOW =
    "The time as set:\nnot a running clock\nSet it before each\nround of sights\n1 Date  2 Time, UTC";


Page *getRootMenu() {
    MainMenu *start = new MainMenu();
    start->helpNote = HELP_START;

    // The pages more than one menu opens: each made once
    Page *executePlan = new ExecutePlan();
    executePlan->helpNote = HELP_EXECUTE;
    Page *newSight = new ObservationWizard("New sight");
    Page *calculate = new CalculateIntercepts();

    // ************** 1 2 3: the sights' three steps, as the work goes
    start->add(executePlan, "Exec");
    start->add(newSight, "Sight");
    start->add(calculate, "Fix");

    // ************** Q: Sky, the sights and their plan
    MenuBase *sky = start->add(new MenuBase("Sky"), "Sky");
    sky->add(executePlan);
    sky->add(newSight);
    sky->add(calculate);
    // Without a position, from two sights and which was on the left
    sky->add(new TwoSightFix())->helpNote = HELP_TWO_SIGHT;
    sky->add(new PlotResult());

    MenuBase *observations = sky->add(new MenuBase("Observations"));
    observations->add(new ListObservations());
    observations->add(new ClearObservations());
    observations->add(new ResetObservations());

    MenuBase *plan = sky->add(new MenuBase("Plan"));
    plan->helpNote = HELP_PLAN;
    plan->add(new PlanWizard())->helpNote = HELP_PLAN;
    plan->add(new ShowPlan());
    plan->add(new SkyList());
    plan->add(new SkyPlanisphere())->helpNote = HELP_PLANISPHERE;
    // Without a position: the sky of every twilight of the date
    plan->add(new TwilightSky());
    plan->add(new ClearPlan());

    // ************** W: Time
    MenuBase *time = start->add(new MenuBase("Time"), "Time");
    ValuePage *now = static_cast<ValuePage *>(time->add(new NowValue()));
    now->helpNote = HELP_NOW;
    now->add('1', "Date", new DateWizard());
    now->add('2', "Time", new TimeWizard());
    time->add(new DayAlmanacView());
    time->add(new AlmanacChooser());
    // The lunar distances as the sights go: plan, then shoot; or one at once
    MenuBase *lunar = time->add(new MenuBase("Lunar distances"));
    lunar->add(new LunarExecute());
    lunar->add(new LunarPlanView());
    lunar->add(new LunarDistanceWizard());
    time->add(new EclipseList());
    time->add(new WatchRateView())->helpNote = HELP_WATCH_RATE;

    // ************** E: Places
    MenuBase *placesMenu = start->add(new MenuBase("Places"), "Place");

    Page *originWizard = new OriginPointWizard();
    Page *originFromFix = new PlaceFromFix("From last fix", true);
    Page *originFromWaypoint = new FindWaypoint("From waypoint", FIND_ORIGIN);
    ValuePage *origin = static_cast<ValuePage *>(placesMenu->add(new PlaceValue(true)));
    origin->helpNote = HELP_PLACE;
    origin->add('1', "Type", originWizard);
    origin->add('2', "Fix", originFromFix);
    origin->add('3', "Waypt", originFromWaypoint);
    origin->add('q', "Nearby", new NearbyPlaces(true));
    origin->add('w', "Clear", new ClearOrigin());

    Page *destinationWizard = new DestinationPointWizard();
    Page *destinationFromFix = new PlaceFromFix("From last fix", false);
    Page *destinationFromWaypoint = new FindWaypoint("From waypoint", FIND_DESTINATION);
    ValuePage *destination = static_cast<ValuePage *>(placesMenu->add(new PlaceValue(false)));
    destination->helpNote = HELP_PLACE;
    destination->add('1', "Type", destinationWizard);
    destination->add('2', "Fix", destinationFromFix);
    destination->add('3', "Waypt", destinationFromWaypoint);
    destination->add('q', "Nearby", new NearbyPlaces(false));
    destination->add('w', "Clear", new ClearDestination());

    // When a calculation finds a place missing: the same three ways to set it, the same pages
    PlaceStep *originStep = new PlaceStep("No origin set", true);
    originStep->add(originWizard);
    originStep->add(originFromFix);
    originStep->add(originFromWaypoint);
    PlaceStep *destinationStep = new PlaceStep("No destination set", false);
    destinationStep->add(destinationWizard);
    destinationStep->add(destinationFromFix);
    destinationStep->add(destinationFromWaypoint);

    MenuBase *waypointsMenu = placesMenu->add(new MenuBase("Waypoints"));
    waypointsMenu->add(new FindWaypoint());
    waypointsMenu->add(new NewWaypoint());
    waypointsMenu->add(new SavePositionWaypoint("Save the fix", true));
    waypointsMenu->add(new SavePositionWaypoint("Save the origin", false));

    placesMenu->add(new FindLight());
    placesMenu->add(new IdentifyLight())->helpNote = HELP_LIGHT_SEEN;

    MenuBase *routes = placesMenu->add(new MenuBase("Routes"));
    RouteView *routeView = new RouteView();
    routes->add(new RouteList(routeView));
    routes->add(new NewRoute(routeView));
    routes->add(new CurrentLeg());

    // ************** A: Passage, the values of the way and the calculations on them
    MenuBase *passage = start->add(new MenuBase("Passage"), "Passage");

    Page *courseWizard = new CourseWizard();
    Page *distanceWizard = new DistanceWizard();
    ValuePage *course = static_cast<ValuePage *>(passage->add(new ScalarValue(ScalarValue::COURSE)));
    course->add('1', "Set", courseWizard);
    course->add('w', "Clear", new ClearCourse());
    ValuePage *speed = static_cast<ValuePage *>(passage->add(new ScalarValue(ScalarValue::SPEED)));
    speed->add('1', "Set", new SpeedWizard());
    speed->add('w', "Clear", new ClearSpeed());
    ValuePage *distance = static_cast<ValuePage *>(passage->add(new ScalarValue(ScalarValue::DISTANCE)));
    distance->add('1', "Set", distanceWizard);
    distance->add('w', "Clear", new ClearDistance());
    ValuePage *duration = static_cast<ValuePage *>(passage->add(new ScalarValue(ScalarValue::DURATION)));
    duration->add('1', "Set", new DurationWizard());
    duration->add('w', "Clear", new ClearDuration());

    for (ValuePage *value : { course, speed, distance, duration }) {
        value->helpNote = HELP_SCALAR;
    }

    ValuePage *odometer = static_cast<ValuePage *>(passage->add(new OdometerValue()));
    odometer->helpNote = HELP_ODOMETER;
    odometer->add('1', "Travel to dest.", new TravelToDestination());
    odometer->add('w', "Clear", new ClearOdometer());

    MenuBase *calculations = passage->add(new MenuBase("Calculate"));
    calculations->add(new LoxoDistanceWizard(originStep, destinationStep));
    calculations->add(new LoxoDestinationWizard(originStep, courseWizard, distanceWizard));
    calculations->add(new CourseOffsetCalculationWizard(originStep, destinationStep));
    calculations->add(new GreatCircleWizard(originStep, destinationStep));

    // The boat's compass: its deviation, the curve, the observations it is fitted to (info/magnetic.md)
    MenuBase *compass = passage->add(new MenuBase("Compass"));
    compass->add(new DeviationAtHeading())->helpNote = HELP_DEVIATION;
    compass->add(new DeviationCurveView())->helpNote = HELP_CURVE;
    compass->add(new CompassList());
    compass->add(new CardEntryWizard());
    compass->add(new ClearCompassLog());
    compass->add(new SteerByBody())->helpNote = HELP_STEER;
    // The own variation, from the chart, or automatic, the model's (todo 3.4): kept with the settings
    ValuePage *variation = static_cast<ValuePage *>(compass->add(new OwnVariationValue()));
    variation->helpNote = HELP_VARIATION;
    variation->add('1', "Set", new OwnVariationWizard());
    variation->add('w', "Automatic", new AutomaticVariation());

    // ************** S: Device, its health, settings and maintenance
    MenuBase *device = start->add(new MenuBase("Device"), "Device");
    MenuBase *health = device->add(new MenuBase("Health"));
    health->add(new HealthScreen());
    health->add(new SelfTest());
    Page *fileCheck = health->add(new FileCheck());
    health->add(new BackgroundCheck());
    health->add(new FileRepair());

    MenuBase *settings = device->add(new MenuBase("Settings"));
    settings->add(new HeightOfEyeWizard());
    settings->add(new IndexErrorWizard());
    settings->add(new ShapeRatioWizard())->helpNote = HELP_SHAPE_RATIO;
    settings->add(new PlanViewChoice())->helpNote = HELP_PLAN_DISPLAY;
    settings->add(new NightChoice());
    settings->add(new LoggingChoice());
    settings->add(new HeadingsChoice())->helpNote = HELP_HEADINGS;

    // Maintenance is to have refreshing the copies as well
    MenuBase *maintenance = device->add(new MenuBase("Maintenance"));
    maintenance->add(new VitalsScreen());
    maintenance->add(new FlashSpanWizard());
    maintenance->add(new CompactWaypoints());
    maintenance->add(new FormatFlash());

    // NaviView in a browser, WiFi on only while the page is open (info/web-view.md)
    device->add(new WebView())->helpNote = HELP_WEB;

    return new Welcome(start, fileCheck);
}
