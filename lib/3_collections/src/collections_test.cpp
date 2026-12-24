#include "collections_test.h"
#include "collections.h"
#include "light_character.h"
#include <location_hash.h>
#include <waypoint_library.h>
#include <self_test.h>
#include <string.h>
#include <strings.h>

// Places spread through the file: the first, the last, and between
static constexpr uint32_t SAMPLES = 50;

// Whether what is typed finds a slot among the results
/*
 * The Admiralty number a description closes with, where it has one (NaviMeris collections_osm.describe): a last word of
 * capitals then digits, E0350, A0665.8. Empty if none
 */
static file_string admiralty_number(const char *description) {
    file_string number = {};
    const char *last = strrchr(description, ' ');
    const char *word = last != nullptr ? last + 1 : description;
    size_t letters = 0;

    while (word[letters] >= 'A' && word[letters] <= 'Z') {
        letters++;
    }

    bool rest = letters > 0 && letters <= 2 && word[letters] >= '0' && word[letters] <= '9';

    for (size_t n = letters; rest && word[n] != 0; n++) {
        rest = (word[n] >= '0' && word[n] <= '9') || word[n] == '.';
    }

    if (rest && strlen(word) <= FILE_STRING_LENGTH) {
        strncpy(number.buffer, word, FILE_STRING_LENGTH);
    }

    return number;
}

static bool finds(Collection &collection, const file_string &typed, const uint32_t slot) {
    const index_result_t found = collection.lookup(collection.sanitise(typed));

    for (int n = 0; n < found.count; n++) {
        if (found.results[n] == slot) {
            return true;
        }
    }

    return false;
}

// Whether c is a digit
// Whether the run of the deepest cell a hash leads to in the location index lists a slot, that cell no shorter than the
// collection is listed from, and the cells shorter without a run (listed_from); the run's length counted
static bool near_itself(Collection &collection, const uint8_t listedFrom, const file_string &hash, const uint32_t slot,
                        uint32_t *length) {
    location_path_t path;
    bool found = false;
    bool last = false;
    uint32_t listed = 0;
    *length = 0;

    if (!collection.locationPath(hash, listedFrom, &path) || path.deepest < listedFrom) {
        collection.close();
        return false;
    }

    for (uint32_t entry = path.first[path.deepest]; !last && collection.runEntry(entry, &listed, &last); entry++) {
        found = found || listed == slot;
        (*length)++;
    }

    collection.close();
    return found && *length == path.length[path.deepest];
}

static bool digit(const char c) {
    return c >= '0' && c <= '9';
}

/*
 * The word of a name at a place in it, the first 0; empty beyond its last. Words as NaviMeris indexes them: apart at
 * a space, at a hyphen not between digits, and at an apostrophe after a single letter, L'Armandeche is L and
 * Armandeche; a dot not between digits left out, St. is St (collections_osm.py, index_words; an apostrophe after a
 * filler word too, which the device has not the list of)
 */
static file_string word_of(const file_string &name, const int place) {
    file_string word = {};
    int at = 0;
    bool apart = true;
    size_t length = 0;
    size_t inWord = 0;

    for (size_t n = 0; n < FILE_STRING_LENGTH && name.buffer[n] != 0; n++) {
        const char c = name.buffer[n];
        const bool numeric = n > 0 && digit(name.buffer[n - 1]) && digit(name.buffer[n + 1]);

        if (c == ' ' || (c == '-' && !numeric) || (c == '\'' && inWord == 1)) {
            at += apart ? 0 : 1;
            apart = true;
            inWord = 0;
            continue;
        }

        if (c == '.' && !numeric) {
            continue;
        }

        apart = false;
        inWord++;

        if (at == place && length < FILE_STRING_LENGTH) {
            word.buffer[length++] = c;
        }
    }

    return word;
}

// Whether text holds word, case aside
static bool holds(const char *text, const char *word) {
    const size_t length = strlen(word);

    for (const char *at = text; *at != 0; at++) {
        if (strncasecmp(at, word, length) == 0) {
            return true;
        }
    }

    return length == 0;
}

// Whether what is typed finds a light whose name holds it, without case: the index read by name
static bool finds_named(Collection &collection, const file_string &typed) {
    const index_result_t found = collection.lookup(collection.sanitise(typed));
    waypoint_t light;
    bool named = false;

    for (int n = 0; n < found.count && !named; n++) {
        const bool got = collection.get(found.results[n], &light);
        named = got && holds(light.name.buffer, typed.buffer);
    }

    return named;
}

// Whether a name is one a place without a name is called by, what it is and its whole degrees, Light 54N132W: found by
// its number alone where its collection says so (NaviFication index_unnamed)
static bool position_named(const file_string &name) {
    const char *last = strrchr(name.buffer, ' ');
    const char *c = last != nullptr ? last + 1 : "";
    int parts = 0;

    // Digits, N or S, digits, E or W
    for (int part = 0; part < 2; part++) {
        const char *start = c;

        while (digit(*c)) {
            c++;
        }

        const bool letter = part == 0 ? (*c == 'N' || *c == 'S') : (*c == 'E' || *c == 'W');
        parts += c > start && letter ? 1 : 0;
        c += letter ? 1 : 0;
    }

    return parts == 2 && *c == 0;
}

// Whether a place is of a kind its collection finds by no name, as an anchorage: its description's first word one of
// the collection's unindexed kinds (NaviFication unindexed_kinds)
static bool of_unindexed_kind(const char *kinds, const char *description) {
    const char *end = strchr(description, ' ');
    const size_t length = end != nullptr ? (size_t) (end - description) : strlen(description);

    for (const char *kind = kinds; length > 0 && *kind != 0; kind = strchr(kind, ',') ? strchr(kind, ',') + 1 : "") {
        const char *comma = strchr(kind, ',');
        const size_t kindLength = comma != nullptr ? (size_t) (comma - kind) : strlen(kind);

        if (kindLength == length && strncmp(kind, description, length) == 0) {
            return true;
        }
    }

    return false;
}

// One collection's sample of places, each read, found by its name and its number, in its location index's list
static void test_collection(self_test_t *test, const uint8_t number) {
    Collection &places = collection(number);
    const char *label = COLLECTIONS[number].label;

    if (!places.present()) {
        collections_done();
        test_note(test, "%s: not on the card, nothing to test; not needed for a fix", label);
        return;
    }

    char name[64];
    const uint32_t count = places.count();
    snprintf(name, sizeof(name), "%s: places in the file", label);
    check_true(test, name, count > 0);

    uint32_t read = 0;
    uint32_t foundByName = 0;
    uint32_t foundByNumber = 0;
    uint32_t withAdmiralty = 0;
    uint32_t foundByAdmiralty = 0;
    uint32_t hashesAgree = 0;
    uint32_t described = 0;
    uint32_t unnamed = 0;
    uint32_t nearItself = 0;
    uint32_t longestRun = 0;
    waypoint_t light;

    for (uint32_t n = 0; n < SAMPLES && count > 0; n++) {
        const uint32_t slot = (uint32_t) ((uint64_t) n * (count - 1) / (SAMPLES - 1));
        const bool got = places.get(slot, &light);

        if (!got) {
            continue;
        }

        read++;
        // The index's key leads with the name's own first word, which the device cannot tell: one of its words finds it
        bool named = false;
        const bool byNumberAlone = position_named(light.name) ||
                                   of_unindexed_kind(COLLECTIONS[number].unindexedKinds, light.description.buffer);
        unnamed += byNumberAlone ? 1 : 0;

        // A collection without a name index is seen near alone: nothing to find by name or number
        for (int place = 0; places.hasIndex() && !named && word_of(light.name, place).buffer[0] != 0; place++) {
            named = finds_named(places, word_of(light.name, place));
        }

        foundByName += named || byNumberAlone ? 1 : 0;

        if (places.hasIndex() && !named && !byNumberAlone) {
            test_note(test, "%s: %s not found by any word of its name", label, light.name.buffer);
        }
        // Found by its Admiralty number, where its description gives one; never by its own number, which changes
        const file_string admiralty = admiralty_number(light.description.buffer);
        withAdmiralty += places.hasIndex() && admiralty.buffer[0] != 0 ? 1 : 0;
        foundByAdmiralty += places.hasIndex() && admiralty.buffer[0] != 0 && finds(places, admiralty, slot) ? 1 : 0;
        foundByNumber += places.hasIndex() && finds(places, waypoint_number_key(light.number), slot) ? 1 : 0;
        described += light.description.buffer[0] != 0 ? 1 : 0;

        const file_string hash = location_hash(light.position.location);
        const bool agrees = strcmp(hash.buffer, light.locationHash.buffer) == 0;
        hashesAgree += agrees ? 1 : 0;

        if (!agrees) {
            test_note(test, "%s: %s, the pipeline's hash %s, the device's %s", label, light.name.buffer,
                      light.locationHash.buffer, hash.buffer);
        }

        uint32_t run = 0;
        const bool near = near_itself(places, COLLECTIONS[number].listedFrom, hash, slot, &run);
        nearItself += near ? 1 : 0;
        longestRun = run > longestRun ? run : longestRun;

        if (!near) {
            test_note(test, "%s: %s not in the location index's list its own hash %s leads to", label,
                      light.name.buffer, hash.buffer);
        }
    }

    test_note(test, "%s: %lu places, %lu of %lu read described, %lu without a name, found by their number", label,
              (unsigned long) count, (unsigned long) described, (unsigned long) read, (unsigned long) unnamed);
    snprintf(name, sizeof(name), "%s: every place sampled read", label);
    check_true(test, name, read == SAMPLES);
    // Every name by its key, at its slot, is NaviMeris's check: the device has not the word lists that make the keys
    if (places.hasIndex()) {
        snprintf(name, sizeof(name), "%s: a word of each name finds a place so named", label);
        check_true(test, name, foundByName == read);
        // A number two lights share finds the first of them alone
        test_note(test, "%s: %lu of %lu sampled with an Admiralty number found by it", label,
                  (unsigned long) foundByAdmiralty, (unsigned long) withAdmiralty);
        snprintf(name, sizeof(name), "%s: those with an Admiralty number found by it, nearly all", label);
        check_true(test, name, foundByAdmiralty * 10 >= withAdmiralty * 9);
        snprintf(name, sizeof(name), "%s: none found by its own number, which changes", label);
        check_true(test, name, foundByNumber == 0);
    } else {
        test_note(test, "%s: no name index, seen near alone; nothing found by name", label);
        snprintf(name, sizeof(name), "%s: without a name index, nothing found by name", label);
        check_true(test, name, places.lookup(places.sanitise(waypoint_number_key(1))).count == 0);
    }
    snprintf(name, sizeof(name), "%s: the pipeline's location hash the device's", label);
    check_true(test, name, hashesAgree == read);
    snprintf(name, sizeof(name), "%s: a collection's provenance", label);
    check_true(test, name, read > 0 && light.provenance == WAYPOINT_COLLECTION);
    // The tree is cut where a list fits on a screen: the run a hash leads to is short, but where a cell's places are
    // more than the next character's cells part
    test_note(test, "%s: the longest run sampled of the location index %lu places", label, (unsigned long) longestRun);
    snprintf(name, sizeof(name), "%s: each in its location index's list its own hash leads to", label);
    check_true(test, name, nearItself == read);
    collections_done();
}

// The icons by the first words of a description: the words and more after a space, or the words alone, take the icon;
// the words run on into another, or no such words, the collection's mark
static void test_place_marks(self_test_t *test) {
    uint32_t right = 0;

    for (uint8_t n = 0; n < DESCRIPTION_ICON_COUNT; n++) {
        const description_icon_t &icon = DESCRIPTION_ICONS[n];
        const char *plain = COLLECTIONS[icon.collection].mark;
        char followed[40];
        char runOn[40];
        snprintf(followed, sizeof(followed), "%s buoy VQ", icon.words);
        snprintf(runOn, sizeof(runOn), "%sx buoy", icon.words);

        const bool rightIcon = strcmp(place_mark(icon.collection, followed), icon.mark) == 0 &&
                               strcmp(place_mark(icon.collection, icon.words), icon.mark) == 0;
        const bool rightPlain = strcmp(place_mark(icon.collection, runOn), plain) == 0 &&
                                strcmp(place_mark(icon.collection, ""), plain) == 0;
        right += rightIcon && rightPlain ? 1 : 0;

        if (!rightIcon || !rightPlain) {
            test_note(test, "Marks: %s of %s marked wrongly", icon.words, COLLECTIONS[icon.collection].label);
        }
    }

    test_note(test, "Marks: %u descriptions marked by an icon of their own", (unsigned) DESCRIPTION_ICON_COUNT);
    check_true(test, "Marks: a place's icon by the first words of its description", right == DESCRIPTION_ICON_COUNT);
}

// A light seen: its kind, its groups, its colour and its period
static light_character_t seen_light(const light_kind_t kind, const uint8_t first, const uint8_t second,
                                    const uint8_t colours, const float period) {
    light_character_t seen;
    seen.kind = kind;
    seen.groups[0] = first;
    seen.groups[1] = second;
    seen.groupCount = first == 0 ? 0 : second == 0 ? 1 : 2;
    seen.colours = colours;
    seen.period = period;
    return seen;
}

// The characters as NaviMeris writes them, read; and the lights seen matched, Formentor and Punta Nati among them
static void test_light_characters(self_test_t *test) {
    light_character_t read[LIGHT_MOST_PARTS];
    float range = 0;

    const uint8_t formentor = parse_light_characters("Fl(4)W.20s210m22M E0300", read, LIGHT_MOST_PARTS);
    check_true(test, "light character: Fl(4)W.20s210m22M E0300, the Admiralty number read past",
               formentor == 1 && read[0].kind == LIGHT_FLASHING && read[0].groupCount == 1 && read[0].groups[0] == 4 &&
               read[0].colours == LIGHT_WHITE && read[0].period == 20 && read[0].range == 22);

    const uint8_t nati = parse_light_characters("Fl(3+1)W.20s42m16M", read, LIGHT_MOST_PARTS);
    check_true(test, "light character: Fl(3+1)W.20s42m16M, a group of three and one",
               nati == 1 && read[0].groupCount == 2 && read[0].groups[0] == 3 && read[0].groups[1] == 1 &&
               light_flashes(read[0]) == 4);

    const uint8_t sectors = parse_light_characters("IsoWRG.8s22/18/17M", read, LIGHT_MOST_PARTS);
    check_true(test, "light character: IsoWRG.8s22/18/17M, sectors, the greatest range",
               sectors == 1 && read[0].kind == LIGHT_ISOPHASE &&
               read[0].colours == (LIGHT_WHITE | LIGHT_RED | LIGHT_GREEN) && read[0].period == 8 &&
               read[0].range == 22);

    // A south cardinal's composite as NaviMeris writes it, Q+LFl(6), and as the charts do, Q(6)+LFl
    const uint8_t two = parse_light_characters("Aero Al.FlWG.10s + Q+LFl(6)W.15s", read, LIGHT_MOST_PARTS);
    check_true(test, "light character: an aero alternating light and a south cardinal's composite, two parts",
               two == 2 && read[0].alternating && read[0].kind == LIGHT_FLASHING && read[0].period == 10 &&
               read[1].kind == LIGHT_QUICK && read[1].groups[0] == 6 && read[1].period == 15);
    const uint8_t charts = parse_light_characters("Q(6)+LFlW.15s", read, LIGHT_MOST_PARTS);
    check_true(test, "light character: the composite written the charts' way",
               charts == 1 && read[0].kind == LIGHT_QUICK && read[0].groups[0] == 6 && read[0].colours == LIGHT_WHITE &&
               read[0].period == 15);

    check_true(test, "light character: words that are none, a harbour's, give none",
               parse_light_characters("Marina VHF 9 Fuel 300 berths", read, LIGHT_MOST_PARTS) == 0 &&
               parse_light_characters("", read, LIGHT_MOST_PARTS) == 0);

    const light_character_t fourWhite = seen_light(LIGHT_FLASHING, 4, 0, LIGHT_WHITE, 20);
    check_true(test, "light seen: Fl(4) W 20s is Formentor's, and a near miss of Punta Nati's Fl(3+1)",
               match_description(fourWhite, "Fl(4)W.20s210m22M E0300", &range) == LIGHT_MATCH && range == 22 &&
               match_description(fourWhite, "Fl(3+1)W.20s42m16M", &range) == LIGHT_NEAR);
    check_true(test, "light seen: the period timed 21.5 s is 20 s; 23 s a near miss; 26 s not it",
               match_description(seen_light(LIGHT_FLASHING, 4, 0, LIGHT_WHITE, 21.5f), "Fl(4)W.20s", &range) ==
               LIGHT_MATCH &&
               match_description(seen_light(LIGHT_FLASHING, 4, 0, LIGHT_WHITE, 23), "Fl(4)W.20s", &range) ==
               LIGHT_NEAR &&
               match_description(seen_light(LIGHT_FLASHING, 4, 0, LIGHT_WHITE, 26), "Fl(4)W.20s", &range) ==
               LIGHT_NO_MATCH);
    check_true(test, "light seen: grouped otherwise and the period off both is not it",
               match_description(seen_light(LIGHT_FLASHING, 4, 0, LIGHT_WHITE, 23), "Fl(3+1)W.20s", &range) ==
               LIGHT_NO_MATCH);
    check_true(test, "light seen: another colour, another count, another kind are not it; no colour or period given, "
               "not held against it",
               match_description(seen_light(LIGHT_FLASHING, 4, 0, LIGHT_RED, 20), "Fl(4)W.20s", &range) ==
               LIGHT_NO_MATCH &&
               match_description(seen_light(LIGHT_FLASHING, 3, 0, LIGHT_WHITE, 20), "Fl(4)W.20s", &range) ==
               LIGHT_NO_MATCH &&
               match_description(seen_light(LIGHT_OCCULTING, 4, 0, LIGHT_WHITE, 20), "Fl(4)W.20s", &range) ==
               LIGHT_NO_MATCH &&
               match_description(seen_light(LIGHT_FLASHING, 4, 0, 0, 0), "Fl(4)W.20s", &range) == LIGHT_MATCH);
    check_true(test, "light seen: a single flash is Fl and Fl(1) alike; one sector's colour finds the light",
               match_description(seen_light(LIGHT_FLASHING, 1, 0, LIGHT_WHITE, 5), "FlW.5s", &range) == LIGHT_MATCH &&
               match_description(seen_light(LIGHT_ISOPHASE, 0, 0, LIGHT_RED, 8), "IsoWRG.8s", &range) ==
               LIGHT_MATCH);
}

void test_collections(self_test_t *test) {
    test_light_characters(test);

    for (uint8_t number = 0; number < COLLECTION_COUNT; number++) {
        test_collection(test, number);
    }

    test_place_marks(test);
}
