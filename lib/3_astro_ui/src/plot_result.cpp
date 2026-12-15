#include "stars_ui.h"
#include <algorithm>
#include <angles.h>
#include <ephemeris_files.h>
#include <geodesy.h>
#include <logging.h>
#include <observation_files.h>
#include <vector.h>


// nm. The bold circle of the plot, and the smallest radius that sets its scale. Smaller than the legendary radius, so
// that a tight fix is not cramped inside it
static constexpr double PLOT_FLOOR_RADIUS = 5.0;

// The colours are RGB565: a uint32_t colour would be taken as RGB888
static constexpr uint16_t PLOT_INTERCEPT_COLOUR = TFT_WHITE;
static constexpr uint16_t PLOT_GOOD_COLOUR = TFT_GREEN;
static constexpr uint16_t PLOT_BAD_COLOUR = TFT_RED;
static constexpr uint16_t PLOT_LEGENDARY_COLOUR = TFT_GOLD;
static constexpr uint16_t PLOT_FLOOR_COLOUR = TFT_DARKGREY;
static constexpr uint16_t PLOT_LABEL_COLOUR = TFT_WHITE;
// A light blue: pure blue is too dark to see on black
static constexpr uint16_t PLOT_SELECTED_COLOUR = 0x547F;
// A grey a step darker than the floor circle, so that the two are told apart: 88, 93, 88
static constexpr uint16_t PLOT_RUN_COLOUR = 0x5AEB;

// Pixels, the arrowhead of a point off the screen
static constexpr int32_t PLOT_ARROW_LENGTH = 6;
static constexpr int32_t PLOT_ARROW_HALF_WIDTH = 3;

// A radius in nm as pixels, kept to what can be drawn
static int32_t to_pixels(const double nm, const double scale) {
    return (int32_t) lround(std::min(nm * scale, 10000.0));
}

// The axes of the plot at the fix, east and north in its tangent plane. At a pole any direction is south; east is then
// taken along the y axis
static void plot_axes(const Vector3D &fix, Vector3D *north, Vector3D *east) {
    const bool axesFound = horizon_axes(fix, north, east);

    *east = axesFound ? *east : Vector3D{ .x = 0, .y = 1, .z = 0 };
    *north = axesFound ? *north : cross(fix, *east);
}

void PlotResult::enter() {
    selected = keepSelection ? selected : NO_OBSERVATION;
    keepSelection = false;
    draw();
}

void PlotResult::draw() {
    const char *problem = wrapPlot();

    if (problem != nullptr) {
        screen.restoreLayout();
        screen.message.show(parent, problem);
        return;
    }

    screen.updateFullScreen();
}

// The arrow keys, unshifted: ; up and , left step back, . down and / right step forward. No pages: - and = nothing
bool PlotResult::notifyCharacter(const char c) {
    const int32_t direction = arrow_step(c);

    if (direction != 0) {
        step(direction);
    }

    return false;
}

// No observation first, then each observation of the result in turn, stopping at the ends
void PlotResult::step(const int32_t direction) {
    const int32_t last = (int32_t) result.observationCount;
    const int32_t current = selected == NO_OBSERVATION ? 0 : selected + 1;
    const int32_t moved = current + direction;
    const int32_t next = moved < 0 ? 0 : moved > last ? last : moved;

    selected = next == 0 ? NO_OBSERVATION : next - 1;
    draw();
}

// The result as text, with its position, a message; from there any key shows the run, and from that the menu
void PlotResult::showText() {
    describe_fix(result.fix, text, sizeof(text));
    fixShown = true;

    screen.restoreLayout();
    screen.message.show(this, text, result.fix.position);
}

void PlotResult::resume() {
    if (reduction.observationWanted) {
        reduction.observationWanted = false;
        openSelected();
        return;
    }

    if (!fixShown) {
        enter();
        return;
    }

    fixShown = false;
    describe_run(result.fix, text, sizeof(text));
    screen.message.show(parent, text);
}

void PlotResult::notifyEnter() {
    if (selected == NO_OBSERVATION) {
        showText();
        return;
    }

    // The sight as it was reduced; back comes back to the plot, with the selection kept
    keepSelection = true;
    screen.restoreLayout();
    reduction.setSight(&selectedObservation);
    reduction.open(this);
}


// ************** The sight's reduction

void SightReductionView::setSight(const result_observation_t *shown) {
    sight = shown;
}

// The angles as the sextant and the chart take them, the azimuth as it is plotted
void SightReductionView::enter() {
    observationWanted = false;
    screen.clearScreen();

    const timepoint_t &time = sight->time;
    screen.printf("%s %02lu:%02lu:%02lu\n", starNames.getName(sight->body).buffer, (unsigned long) time.hour,
                  (unsigned long) time.minute, (unsigned long) time.second);

    // An observation that was not reduced at the fix has all zero
    if (sight->observedAltitude == 0) {
        screen.println("Not reduced at the fix");
        screen.printBottomCorners("1: Observation", "");
        screen.update();
        return;
    }

    char text[24];
    const double greenwich = rad2deg(sight->greenwichHourAngle);
    const double declination = rad2deg(sight->declination);

    format_dm(text, sizeof(text), greenwich);
    screen.printf("GHA %s\n", text);
    format_dm(text, sizeof(text), fabs(declination));
    screen.printf("Dec %s %c\n", text, declination < 0 ? 'S' : 'N');
    format_dm(text, sizeof(text), rad2deg(sight->observedAltitude));
    screen.printf("Ho  %s\n", text);
    format_bearing(text, sizeof(text), rad2deg(sight->azimuth));
    screen.printf("Zn  %s\n", text);
    // In nm, which are minutes of arc: positive is towards the body; none when it rounds to nothing
    const bool none = fabs(sight->residual) < 0.05;
    screen.printf("Res %.1f' %s\n", fabs(sight->residual), none ? "" : sight->residual < 0 ? "away" : "towards");
    screen.printBottomCorners("1: Observation", "");
    screen.update();
}

bool SightReductionView::notifyCharacter(const char c) {
    if (c == '1') {
        observationWanted = true;
        leave();
        return false;
    }

    return View::notifyCharacter(c);
}

// The selected observation as it is in the list now; back and delete come back to the plot, with the selection kept
void PlotResult::openSelected() {
    keepSelection = true;
    const char *problem = wrapOpenSelected();
    screen.restoreLayout();

    if (problem != nullptr) {
        screen.message.show(this, problem);
        return;
    }

    detail.setObservation((uint32_t) selected, &observation);
    detail.open(this);
}

/*
 * The result keeps the observations as they were. The list may have changed since, by a delete or a Clear, so the
 * observation at the same number must be the same sight: body, time and sight as entered.
 */
const char *PlotResult::wrapOpenSelected() {
    const uint32_t number = (uint32_t) selected;

    if (number >= observationList.getObservationCount()) {
        return "Observation no longer\nin the list";
    }

    const bool fetched = observationList.getObservation(number, &observation);

    if (!fetched) {
        LOG_ERROR("ER0528", "Observation %lu could not be read for showing from the plot", (unsigned long) (number + 1));
        return "Observation\nNOT readable";
    }

    const timepoint_t &listed = observation.step0.timepoint;
    const timepoint_t &logged = selectedObservation.time;
    const bool same =
        observation.step0.body == selectedObservation.body &&
        observation.step0.rawSight == selectedObservation.rawSight &&
        listed.year == logged.year && listed.month == logged.month && listed.day == logged.day &&
        listed.hour == logged.hour && listed.minute == logged.minute && listed.second == logged.second;

    if (!same) {
        return "List has changed:\nnot the same sight";
    }

    return nullptr;
}

void PlotResult::leaveView() {
    screen.restoreLayout();
    leave();
}

// The log the result is plotted from: the flash's last result where it is there (last_result_log)
static ResultLog *plotted = nullptr;

const char *PlotResult::wrapPlot() {
    plotted = &last_result_log();
    ResultLog &resultLog = *plotted;
    const bool opened = resultLog.begin();

    if (!opened) {
        LOG_ERROR("ER0524", "Result log could not be opened for plotting");
        return "Result log\nNOT available";
    }

    const uint32_t count = resultLog.results.getCount();

    if (count == 0) {
        resultLog.end();
        return "No results yet\nCalculate first";
    }

    const bool fetched = resultLog.results.get(count - 1, &result);

    if (!fetched) {
        LOG_ERROR("ER0525", "Last result could not be read for plotting");
        resultLog.end();
        return "Last result\nNOT readable";
    }

    if (result.fix.outcome == fix_result_t::NO_FIX || result.fix.outcome == fix_result_t::RUN_TOO_LONG) {
        resultLog.end();
        return "Last result:\nno fix";
    }

    screen.clearFullScreen();

    // The reference circle is a quarter of the height: CEP50, or the 5 nm circle if CEP50 is smaller. The scale is
    // pixels per nm down the screen; across, it is PIXEL_ASPECT times that, so that circles are drawn round
    const int32_t width = screen.canvas->width();
    const int32_t height = screen.canvas->height();
    const double scale = 0.25 * height / std::max(result.fix.cep50, PLOT_FLOOR_RADIUS);

    // Under everything else
    drawRun(width / 2, height / 2, scale);
    drawRings(width / 2, height / 2, scale);
    const char *problem = drawIntercepts(width / 2, height / 2, scale, false);

    if (problem == nullptr) {
        problem = readSelected();
    }

    // The selected observation's intercepts last, over the labels as well, so that nothing covers them
    drawLabels(width, height);

    if (problem == nullptr && selected != NO_OBSERVATION) {
        problem = drawIntercepts(width / 2, height / 2, scale, true);
    }

    resultLog.end();

    LOG_STATUS("Plotted result %lu: CEP50 %.3f nm, CEP75 %.3f nm, %lu intercepts, %.3f px/nm, observation %ld",
               (unsigned long) (count - 1), result.fix.cep50, result.fix.cep75,
               (unsigned long) result.interceptCount, scale, (long) (selected + 1));

    return problem;
}

void PlotResult::drawRings(const int32_t centreX, const int32_t centreY, const double scale) {
    const fix_result_t &fix = result.fix;
    const uint16_t floor_colour = fix.legendary ? PLOT_LEGENDARY_COLOUR : PLOT_FLOOR_COLOUR;
    const uint16_t cep50_colour = fix.outcome == fix_result_t::CONVERGED ? PLOT_GOOD_COLOUR : PLOT_BAD_COLOUR;
    const uint16_t cep75_colour = fix.shape == fix_result_t::HEAVY_TAIL ? PLOT_BAD_COLOUR : PLOT_GOOD_COLOUR;

    // Ellipses in pixels, so that they are circles on the screen: the pixels are higher than they are wide
    const double scaleAcross = scale * PIXEL_ASPECT;

    // Bold: three pixels wide
    const int32_t floorAcross = to_pixels(PLOT_FLOOR_RADIUS, scaleAcross);
    const int32_t floorDown = to_pixels(PLOT_FLOOR_RADIUS, scale);

    for (int32_t widening = -1; widening <= 1; widening++) {
        screen.canvas->drawEllipse(centreX, centreY, floorAcross + widening, floorDown + widening, floor_colour);
    }

    screen.canvas->drawEllipse(centreX, centreY, to_pixels(fix.cep75, scaleAcross), to_pixels(fix.cep75, scale),
                               cep75_colour);
    screen.canvas->drawEllipse(centreX, centreY, to_pixels(fix.cep50, scaleAcross), to_pixels(fix.cep50, scale),
                               cep50_colour);
}

/*
 * The run of a running fix: a line from where the observer was at the earliest sight, back from the fix along the
 * rhumb line of the run, to the fix in the centre. Projected as the intercepts are; the screen clips what is off it.
 * Nothing for a stationary fix
 */
void PlotResult::drawRun(const int32_t centreX, const int32_t centreY, const double scale) {
    const fix_result_t &fix = result.fix;

    if (fix.runSpeed == 0 || fix.runDistance == 0) {
        return;
    }

    position_coords start;
    const bool found = loxodrome_destination(fix.position, normalise_course(fix.runCourse + 180), fix.runDistance,
                                             &start);

    if (!found) {
        LOG_ERROR("ER0533", "The start of the run could not be found for plotting");
        return;
    }

    Vector3D north = {};
    Vector3D east = {};
    plot_axes(fix.position.location, &north, &east);

    // Pixels from the centre, y down the screen; across, the pixels are narrower
    const double x = dot(start.location, east) * NM_PER_RADIAN * scale * PIXEL_ASPECT;
    const double y = -dot(start.location, north) * NM_PER_RADIAN * scale;

    screen.canvas->drawLine(centreX + (int32_t) lround(x), centreY + (int32_t) lround(y), centreX, centreY,
                            PLOT_RUN_COLOUR);
}

/*
 * The pool intercepts of the result, north up: those of the selected observation if participating, the others if
 * not. Offsets from the fix are taken in its tangent plane, east and north: at the distances that are drawn, the
 * same as on the sphere.
 */
const char *PlotResult::drawIntercepts(const int32_t centreX, const int32_t centreY, const double scale,
                                       const bool participating) {
    Vector3D north = {};
    Vector3D east = {};
    plot_axes(result.fix.position.location, &north, &east);
    const uint16_t colour = participating ? PLOT_SELECTED_COLOUR : PLOT_INTERCEPT_COLOUR;

    for (uint32_t i = 0; i < result.interceptCount; i++) {
        result_intercept_t intercept;
        const bool fetched = plotted->intercepts.get(result.firstIntercept + i, &intercept);

        if (!fetched) {
            LOG_ERROR("ER0526", "Intercept %lu of the result could not be read for plotting", (unsigned long) i);
            return "Intercepts\nNOT readable";
        }

        // The result log holds every observation of the list, in order, so the selection is a list number
        const bool part_of_selected = selected != NO_OBSERVATION &&
                                      (intercept.leftObservation == (uint32_t) selected ||
                                       intercept.rightObservation == (uint32_t) selected);

        if (part_of_selected != participating) {
            continue;
        }

        // Pixels from the centre, y down the screen; across, the pixels are narrower
        const double x = dot(intercept.location, east) * NM_PER_RADIAN * scale * PIXEL_ASPECT;
        const double y = -dot(intercept.location, north) * NM_PER_RADIAN * scale;

        drawPoint(centreX, centreY, x, y, colour);
    }

    return nullptr;
}

/*
 * A point on the screen as a dot. Off the screen, as an arrowhead pointing north, south, east or west, its tip where
 * the line from the fix through the point leaves the screen.
 */
void PlotResult::drawPoint(const int32_t centreX, const int32_t centreY, const double x, const double y,
                           const uint16_t colour) {
    const int32_t right = screen.canvas->width() - 1;
    const int32_t bottom = screen.canvas->height() - 1;
    const double screenX = centreX + x;
    const double screenY = centreY + y;

    if (screenX >= 0 && screenX <= right && screenY >= 0 && screenY <= bottom) {
        screen.canvas->fillCircle((int32_t) lround(screenX), (int32_t) lround(screenY), 1, colour);
        return;
    }

    // How far along the line each edge is met; the nearer one is where it leaves the screen
    const double toSide = x > 0 ? (right - centreX) / x : x < 0 ? -centreX / x : INFINITY;
    const double toEnd = y > 0 ? (bottom - centreY) / y : y < 0 ? -centreY / y : INFINITY;
    const double along = std::min(toSide, toEnd);
    const int32_t tipX = (int32_t) lround(std::max(0.0, std::min((double) right, centreX + along * x)));
    const int32_t tipY = (int32_t) lround(std::max(0.0, std::min((double) bottom, centreY + along * y)));
    const int32_t length = PLOT_ARROW_LENGTH;
    const int32_t half = PLOT_ARROW_HALF_WIDTH;

    if (toSide <= toEnd) {
        // East or west edge
        const int32_t baseX = x > 0 ? tipX - length : tipX + length;
        screen.canvas->fillTriangle(tipX, tipY, baseX, tipY - half, baseX, tipY + half, colour);
        return;
    }

    // North or south edge
    const int32_t baseY = y > 0 ? tipY - length : tipY + length;
    screen.canvas->fillTriangle(tipX, tipY, tipX - half, baseY, tipX + half, baseY, colour);
}

// The selected observation as logged with the result, for its verdict and residual
const char *PlotResult::readSelected() {
    if (selected == NO_OBSERVATION) {
        return nullptr;
    }

    const bool fetched = plotted->observations.get(result.firstObservation + (uint32_t) selected,
                                                    &selectedObservation);

    if (!fetched) {
        LOG_ERROR("ER0527", "Observation %ld of the result could not be read for plotting", (long) (selected + 1));
        return "Observation\nNOT readable";
    }

    return nullptr;
}

/*
 * N at the top, north being up. The selected observation's number in the lower left corner, red if the fix did not
 * use it (inaccurate, suspect, or not complete), followed by its residual at the fix in minutes of arc if it was
 * reduced there. A reduced observation always has an altitude; one that was not has all zeroes.
 */
void PlotResult::drawLabels(const int32_t width, const int32_t height) {
    screen.canvas->setTextColor(PLOT_LABEL_COLOUR);
    screen.canvas->setTextDatum(textdatum_t::top_center);
    screen.canvas->drawString("N", width / 2, 0);

    if (selected != NO_OBSERVATION) {
        const bool used = selectedObservation.state == observation_t::COMPLETE;
        const bool reduced = selectedObservation.observedAltitude != 0;
        char number[24];
        snprintf(number, sizeof(number), "%ld", (long) (selected + 1));

        if (reduced) {
            snprintf(number, sizeof(number), "%ld %+.1f'", (long) (selected + 1), selectedObservation.residual);
        }

        screen.canvas->setTextColor(used ? PLOT_SELECTED_COLOUR : PLOT_BAD_COLOUR);
        screen.canvas->setTextDatum(textdatum_t::bottom_left);
        screen.canvas->drawString(number, 0, height - 1);
    }

    // Back to how the rest of the program writes
    screen.canvas->setTextDatum(textdatum_t::top_left);
    screen.canvas->setTextColor(TFT_WHITE, TFT_BLACK);
}
