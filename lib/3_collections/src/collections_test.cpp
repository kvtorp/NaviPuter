#include "collections_test.h"
#include "collections.h"
#include <location_hash.h>
#include <waypoint_library.h>
#include <self_test.h>
#include <string.h>
#include <strings.h>

// Places spread through the file: the first, the last, and between
static constexpr uint32_t SAMPLES = 50;

// Whether what is typed finds a slot among the results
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
// Whether the run of the deepest cell a hash leads to in the location index lists a slot; the run's length counted
static bool near_itself(Collection &collection, const file_string &hash, const uint32_t slot, uint32_t *length) {
    location_path_t path;
    bool found = false;
    bool last = false;
    uint32_t listed = 0;
    *length = 0;

    if (!collection.locationPath(hash, &path)) {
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

void test_collections(self_test_t *test) {
    if (!lights().present()) {
        lights_done();
        test_note(test, "lights: not on the card, nothing to test; not needed for a fix");
        return;
    }

    const uint32_t count = lights().count();
    check_true(test, "lights: places in the file", count > 0);

    uint32_t read = 0;
    uint32_t foundByName = 0;
    uint32_t foundByNumber = 0;
    uint32_t hashesAgree = 0;
    uint32_t described = 0;
    uint32_t nearItself = 0;
    uint32_t longestRun = 0;
    waypoint_t light;

    for (uint32_t n = 0; n < SAMPLES && count > 0; n++) {
        const uint32_t slot = (uint32_t) ((uint64_t) n * (count - 1) / (SAMPLES - 1));
        const bool got = lights().get(slot, &light);

        if (!got) {
            continue;
        }

        read++;
        // The index's key leads with the name's own first word, which the device cannot tell: one of its words finds it
        bool named = false;

        for (int place = 0; !named && word_of(light.name, place).buffer[0] != 0; place++) {
            named = finds_named(lights(), word_of(light.name, place));
        }

        foundByName += named ? 1 : 0;

        if (!named) {
            test_note(test, "lights: %s not found by any word of its name", light.name.buffer);
        }
        foundByNumber += finds(lights(), waypoint_number_key(light.number), slot) ? 1 : 0;
        described += light.description.buffer[0] != 0 ? 1 : 0;

        const file_string hash = location_hash(light.position.location);
        const bool agrees = strcmp(hash.buffer, light.locationHash.buffer) == 0;
        hashesAgree += agrees ? 1 : 0;

        if (!agrees) {
            test_note(test, "lights: %s, the pipeline's hash %s, the device's %s", light.name.buffer,
                      light.locationHash.buffer, hash.buffer);
        }

        uint32_t run = 0;
        const bool near = near_itself(lights(), hash, slot, &run);
        nearItself += near ? 1 : 0;
        longestRun = run > longestRun ? run : longestRun;

        if (!near) {
            test_note(test, "lights: %s not in the location index's list its own hash %s leads to", light.name.buffer,
                      hash.buffer);
        }
    }

    test_note(test, "lights: %lu places, %lu of %lu read described", (unsigned long) count, (unsigned long) described,
              (unsigned long) read);
    check_true(test, "lights: every place sampled read", read == SAMPLES);
    // Every name by its key, at its slot, is NaviMeris's check: the device has not the word lists that make the keys
    check_true(test, "lights: a word of each name finds a light so named", foundByName == read);
    check_true(test, "lights: each found by WP<number>, at its slot", foundByNumber == read);
    check_true(test, "lights: the pipeline's location hash the device's", hashesAgree == read);
    check_true(test, "lights: a collection's provenance", read > 0 && light.provenance == WAYPOINT_COLLECTION);
    // The tree is cut where a list fits on a screen: the run a hash leads to is short, but where a cell's places are
    // more than the next character's cells part
    test_note(test, "lights: the longest run sampled of the location index %lu places", (unsigned long) longestRun);
    check_true(test, "lights: each in the location index's list its own hash leads to, as long as its vertex says",
               nearItself == read);
    lights_done();
}
