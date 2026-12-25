#include "lights_ui.h"
#include <collections.h>
#include <light_character.h>
#include <location_hash.h>
#include <nearby.h>
#include <places.h>
#include <geodesy.h>
#include <angles.h>
#include <headings.h>
#include <vector.h>
#include <logging.h>
#include <Arduino.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static const char *const KIND_CHOICES[] = { "Flashing", "Long flashing", "Quick", "Occulting", "Isophase", "Fixed" };
static const light_kind_t KINDS[] = { LIGHT_FLASHING, LIGHT_LONG_FLASHING, LIGHT_QUICK, LIGHT_OCCULTING,
                                      LIGHT_ISOPHASE, LIGHT_FIXED };
static const char *const KIND_SHORT[] = { "Fl", "LFl", "Q", "Oc", "Iso", "F" };

static const char *const COLOUR_CHOICES[] = { "White", "Red", "Green", "Yellow", "Not sure" };
static const uint8_t COLOUR_BITS[] = { LIGHT_WHITE, LIGHT_RED, LIGHT_GREEN, LIGHT_YELLOW, 0 };
static const char *const COLOUR_SHORT[] = { "W", "R", "G", "Y", "" };

// The cells of this length, some 84 nm a side, list the places within 42 nm of any position in them: as far as a
// light is seen. Nautical miles: within reach where a description gives no range
static constexpr int SEARCH_LENGTH = 7;
static constexpr float DEFAULT_REACH_NM = 30;
static constexpr float FARTHEST_REACH_NM = 42;


// The most marks the stopwatch counts: the mean of the intervals is all that is kept
static constexpr uint32_t MOST_MARKS = 100;

// Under the heading, a light a line
static constexpr uint8_t CANDIDATE_WINDOW = SCREEN_LINES - 1;


// ************** The groups

void GroupInput::printQuestion() {
    if (context[0] != '\0') {
        screen.println(context);
    }

    screen.println("Flashes in a group");
    screen.println("4, or 3+1 for 3 and");
    screen.println("1; Enter on nothing,");
    screen.println("one at a time");

    if (invalid) {
        screen.println("Not a grouping");
    }
}

bool GroupInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '+';
}

void GroupInput::notifyEnter() {
    const char *text = keys.text();
    uint8_t read = 0;
    uint8_t found[4] = {};
    bool good = true;

    for (const char *at = text; *at != 0 && good;) {
        char *end = nullptr;
        const long flashes = strtol(at, &end, 10);
        good = end != at && flashes > 0 && flashes < 100 && read < 4 && (*end == 0 || *end == '+');

        if (good) {
            found[read++] = (uint8_t) flashes;
        }

        at = *end == '+' ? end + 1 : end;
        good = good && !(*end == '+' && end[1] == 0);
    }

    if (!good) {
        LOG_ERROR("ER1805", "Light seen: %s is not a grouping of flashes", text);
        invalid = true;
        keys.clearPrompt();
        draw();
        return;
    }

    memcpy(groups, found, sizeof(groups));
    groupCount = read;
    invalid = false;
    accept();
}


// ************** The period

void PeriodInput::enter() {
    firstMark = 0;
    lastMark = 0;
    marks = 0;
    invalid = false;
    period = 0;
    InputBase::enter();
}

float PeriodInput::timed() const {
    return marks >= 2 ? (float) (lastMark - firstMark) / 1000.0f / (float) (marks - 1) : 0;
}

void PeriodInput::printQuestion() {
    if (context[0] != '\0') {
        screen.println(context);
    }

    screen.println("Period, s: type it,");
    screen.println("or Tab at the start");
    screen.println("of each group seen");

    if (marks == 1) {
        screen.println("Timing: Tab again");
    } else if (marks >= 2) {
        screen.printf("%lu timed: %.1f s\n", (unsigned long) (marks - 1), timed());
    } else if (invalid) {
        screen.println("Not a period");
    } else {
        screen.println("Enter: not known");
    }
}

bool PeriodInput::notifyCharacter(const char c) {
    return (c >= '0' && c <= '9') || c == '.';
}

// The stopwatch: each mark the start of a group, the intervals between them each a period
void PeriodInput::notifyTab() {
    const unsigned long now = millis();
    firstMark = marks == 0 ? now : firstMark;
    lastMark = now;
    marks += marks < MOST_MARKS ? 1 : 0;
    draw();
}

void PeriodInput::notifyEnter() {
    const char *text = keys.text();

    if (text[0] == '\0') {
        period = timed();
        LOG_STATUS("Light seen: period %.2f s, %s", period, marks >= 2 ? "timed" : "not known");
        accept();
        return;
    }

    char *end = nullptr;
    const float typed = strtof(text, &end);

    if (*end != 0 || !(typed > 0) || typed > 120) {
        LOG_ERROR("ER1806", "Light seen: %s is not a period", text);
        invalid = true;
        keys.clearPrompt();
        draw();
        return;
    }

    period = typed;
    accept();
}


// ************** The wizard

void IdentifyLight::enter() {
    state = KIND_ASKED;
    seenText[0] = '\0';
    kindInput.question = "Light seen";
    kindInput.choices = KIND_CHOICES;
    kindInput.count = sizeof(KIND_CHOICES) / sizeof(KIND_CHOICES[0]);
    kindInput.open(this);
}

// What is seen so far, as the charts would write it, above each question
void IdentifyLight::describeSeen() {
    uint8_t index = 0;

    while (index < sizeof(KINDS) && KINDS[index] != kind) {
        index++;
    }

    int written = snprintf(seenText, sizeof(seenText), "Seen: %s", KIND_SHORT[index]);

    if (groupInput.groupCount > 0 && written > 0 && (size_t) written < sizeof(seenText)) {
        written += snprintf(seenText + written, sizeof(seenText) - written, "(");

        for (uint8_t n = 0; n < groupInput.groupCount && (size_t) written < sizeof(seenText); n++) {
            written += snprintf(seenText + written, sizeof(seenText) - written, "%s%u", n > 0 ? "+" : "",
                                (unsigned) groupInput.groups[n]);
        }

        written += snprintf(seenText + written, sizeof(seenText) - written, ")");
    }

    for (uint8_t n = 0; n < sizeof(COLOUR_BITS) && state > COLOUR_ASKED && (size_t) written < sizeof(seenText); n++) {
        if (COLOUR_BITS[n] == colours && colours != 0) {
            written += snprintf(seenText + written, sizeof(seenText) - written, " %s", COLOUR_SHORT[n]);
        }
    }
}

void IdentifyLight::askColour() {
    state = COLOUR_ASKED;
    describeSeen();
    colourInput.context = seenText;
    colourInput.question = "Its colour";
    colourInput.choices = COLOUR_CHOICES;
    colourInput.count = sizeof(COLOUR_CHOICES) / sizeof(COLOUR_CHOICES[0]);
    colourInput.open(this);
}

void IdentifyLight::askPeriod() {
    state = PERIOD_ASKED;
    describeSeen();
    periodInput.context = seenText;
    periodInput.open(this);
}

void IdentifyLight::resume() {
    switch (state) {
        case KIND_ASKED:
            if (!kindInput.set) {
                leave();
                return;
            }

            kind = KINDS[kindInput.chosen];
            groupInput.groupCount = 0;

            // A fixed or isophase light has no groups to count
            if (kind == LIGHT_FIXED || kind == LIGHT_ISOPHASE) {
                askColour();
                return;
            }

            state = GROUPS_ASKED;
            describeSeen();
            groupInput.context = seenText;
            groupInput.open(this);
            return;

        case GROUPS_ASKED:
            if (!groupInput.set) {
                leave();
                return;
            }

            askColour();
            return;

        case COLOUR_ASKED:
            if (!colourInput.set) {
                leave();
                return;
            }

            colours = COLOUR_BITS[colourInput.chosen];

            if (kind == LIGHT_FIXED) {
                periodInput.period = 0;
                search();
                return;
            }

            askPeriod();
            return;

        case PERIOD_ASKED:
            if (!periodInput.set) {
                leave();
                return;
            }

            search();
            return;

        case SHOWN:
            leave();
            return;
    }
}

// Put in among those kept: the matches before the near misses, each the nearest first; the farthest of the worse
// let go when there is no room
static void keep_candidate(light_candidate_t *kept, uint8_t *count, const light_candidate_t &candidate) {
    uint8_t at = *count < LIGHT_CANDIDATES ? *count : LIGHT_CANDIDATES;

    while (at > 0 && (kept[at - 1].match < candidate.match ||
                      (kept[at - 1].match == candidate.match && kept[at - 1].distance > candidate.distance))) {
        if (at < LIGHT_CANDIDATES) {
            kept[at] = kept[at - 1];
        }

        at--;
    }

    if (at >= LIGHT_CANDIDATES) {
        return;
    }

    kept[at] = candidate;
    *count += *count < LIGHT_CANDIDATES ? 1 : 0;
}

/*
 * The lights of a collection within reach of the origin: those its location index lists at the search length, or at
 * the deepest it has above it; each matched to what was seen. The number looked at
 */
static uint32_t search_collection(const uint8_t number, const light_character_t &seen, const position_coords &around,
                                  LightCandidates &results) {
    Collection &places = collection(number);
    const file_string hash = location_hash(around.location);
    const uint8_t from = COLLECTIONS[number].listedFrom;
    location_path_t path;

    if (!places.present() || !places.locationPath(hash, from, &path) || path.deepest < from) {
        return 0;
    }

    const int length = path.deepest < SEARCH_LENGTH ? path.deepest : SEARCH_LENGTH < from ? from : SEARCH_LENGTH;
    uint32_t entry = path.first[length];
    uint32_t slot = 0;
    bool last = false;
    uint32_t looked = 0;
    waypoint_t place;

    while (!last && places.runEntry(entry, &slot, &last)) {
        entry++;

        if (!places.get(slot, &place, true)) {
            continue;
        }

        looked++;
        float range = 0;
        const light_match_t match = match_description(seen, place.description.buffer, &range);
        const double cosine = dot(around.location, place.position.location);
        const float nm = (float) (acos(cosine > 1 ? 1 : cosine < -1 ? -1 : cosine) / RADIANS_PER_NM);
        const float reach = range > 0 ? (range < FARTHEST_REACH_NM ? range : FARTHEST_REACH_NM) : DEFAULT_REACH_NM;

        if (match != LIGHT_NO_MATCH && nm <= reach) {
            keep_candidate(results.candidates, &results.count, { number, slot, (uint8_t) match, nm });
        }
    }

    places.close();
    return looked;
}

void IdentifyLight::search() {
    const position_p origin = places.origin();

    if (origin.provenance == NOT_SET) {
        screen.message.show(parent, "No origin: set the\ndead reckoning as\nthe origin first");
        return;
    }

    light_character_t seen;
    seen.kind = (light_kind_t) kind;
    seen.groupCount = groupInput.groupCount;
    memcpy(seen.groups, groupInput.groups, sizeof(seen.groups));
    seen.colours = colours;
    seen.period = periodInput.period;

    screen.clearScreen();
    screen.println("Looking for lights\nnear the origin...");
    screen.update();

    const unsigned long started = millis();
    results.count = 0;
    results.looked = 0;
    results.around = origin.position;

    // The lighthouses and the navigational lights; the harbours show none of their own
    results.looked += search_collection(COLLECTION_LIGHTS, seen, origin.position, results);
    results.looked += search_collection(COLLECTION_AIDS, seen, origin.position, results);
    collections_done();

    LOG_STATUS("Light seen: %lu lights looked at, %u may be it, in %lu ms", (unsigned long) results.looked,
               (unsigned) results.count, millis() - started);

    if (results.looked == 0) {
        screen.message.show(parent, "No charted lights\nto look at: is the\ncard in?");
        return;
    }

    if (results.count == 0) {
        screen.message.show(parent, "No light near the\norigin shows that,\nnor anything near\nit");
        return;
    }

    state = SHOWN;
    results.open(this);
}


// ************** The candidates

void LightCandidates::enter() {
    marked = 0;
    first = 0;
    showing = false;
    draw();
}

bool LightCandidates::notifyCharacter(const char c) {
    const int32_t step = arrow_step(c);

    if (showing || step == 0 || count == 0) {
        return false;
    }

    const int32_t moved = (int32_t) marked + step;
    marked = moved < 0 ? 0 : moved >= count ? count - 1 : (uint8_t) moved;
    first = marked < first ? marked : marked >= first + CANDIDATE_WINDOW ? marked + 1 - CANDIDATE_WINDOW : first;
    draw();
    return false;
}

void LightCandidates::notifyEnter() {
    if (showing || count == 0) {
        return;
    }

    showing = true;
    drawShown();
}

// From the light shown back to the list; from the list out
void LightCandidates::notifyEsc() {
    if (showing) {
        showing = false;
        draw();
        return;
    }

    View::notifyEsc();
}

void LightCandidates::draw() {
    waypoint_t place;

    screen.clearScreen();
    screen.printf("%u of %lu: = it, ~ near\n", (unsigned) count, (unsigned long) looked);

    for (uint8_t n = first; n < first + CANDIDATE_WINDOW && n < count; n++) {
        const light_candidate_t &candidate = candidates[n];
        const bool read = collection(candidate.collection).get(candidate.slot, &place);
        const char *end = n + 1 < first + CANDIDATE_WINDOW && n + 1 < count ? "\n" : "";

        screen.printf("%s%c%-12.12s%5.1f%s", n == marked ? "▶" : " ", candidate.match == LIGHT_MATCH ? '=' : '~',
                      read ? place.name.buffer : "?", candidate.distance, end);
    }

    collections_done();
    screen.update();
}

// The light marked: its name, its character, its position, and its bearing and distance from the origin
void LightCandidates::drawShown() {
    const light_candidate_t &candidate = candidates[marked];
    waypoint_t place;
    char positionText[32];
    char bearing[16];
    double course = 0;
    double nm = 0;

    const bool read = collection(candidate.collection).get(candidate.slot, &place);
    collections_done();
    screen.clearScreen();

    if (!read) {
        screen.print("Not readable");
        screen.update();
        return;
    }

    format_position(positionText, sizeof(positionText), place.position);
    loxodrome_course_distance(around, place.position, &course, &nm);
    format_heading(bearing, sizeof(bearing), course, around);

    screen.printf("%s%s\n", place_mark(candidate.collection, place.description.buffer), place.name.buffer);
    screen.printf("%s\n", place.description.buffer[0] != 0 ? place.description.buffer : "Character unknown");
    screen.printf("%s\n", positionText);
    screen.printf("%s %.1f nm\n", bearing, nm);
    screen.print(candidate.match == LIGHT_MATCH ? "Shows what was seen" : "A near miss");
    screen.update();
}
