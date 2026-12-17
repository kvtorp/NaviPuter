#include "collections_test.h"
#include "collections.h"
#include <location_hash.h>
#include <waypoint_library.h>
#include <self_test.h>
#include <string.h>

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
    waypoint_t light;

    for (uint32_t n = 0; n < SAMPLES && count > 0; n++) {
        const uint32_t slot = (uint32_t) ((uint64_t) n * (count - 1) / (SAMPLES - 1));
        const bool got = lights().get(slot, &light);

        if (!got) {
            continue;
        }

        read++;
        foundByName += finds(lights(), light.name, slot) ? 1 : 0;
        foundByNumber += finds(lights(), waypoint_number_key(light.number), slot) ? 1 : 0;
        described += light.description.buffer[0] != 0 ? 1 : 0;

        const file_string hash = location_hash(light.position.location);
        const bool agrees = strcmp(hash.buffer, light.locationHash.buffer) == 0;
        hashesAgree += agrees ? 1 : 0;

        if (!agrees) {
            test_note(test, "lights: %s, the pipeline's hash %s, the device's %s", light.name.buffer,
                      light.locationHash.buffer, hash.buffer);
        }
    }

    test_note(test, "lights: %lu places, %lu of %lu read described", (unsigned long) count, (unsigned long) described,
              (unsigned long) read);
    check_true(test, "lights: every place sampled read", read == SAMPLES);
    check_true(test, "lights: each found by its name, at its slot", foundByName == read);
    check_true(test, "lights: each found by WP<number>, at its slot", foundByNumber == read);
    check_true(test, "lights: the pipeline's location hash the device's", hashesAgree == read);
    check_true(test, "lights: a collection's provenance", read > 0 && light.provenance == WAYPOINT_COLLECTION);
    lights_done();
}
