//
// A light's character (info/lights.md, "Identify a light by its character", the user 2026-12-24): read from a place's
// description as NaviMeris writes it, the charts' compact form, Fl(4)W.20s35m21M, Fl(3+1)W.20s, IsoWRG.8s,
// Al.FlWR.10s, several of them joined by " + "; and matched against what the navigator sees, with room in the period,
// as a period counted by eye or timed by hand is seldom exact.
//

#ifndef NAVIPUTER_LIGHT_CHARACTER_H
#define NAVIPUTER_LIGHT_CHARACTER_H
#include <basic_types.h>

// The kinds of light the navigator tells apart by eye; the quick ones, Q, VQ, UQ and their interrupted forms, as one
typedef enum : uint8_t {
    LIGHT_UNKNOWN = 0,
    LIGHT_FIXED,
    LIGHT_FLASHING,
    LIGHT_LONG_FLASHING,
    LIGHT_QUICK,
    LIGHT_OCCULTING,
    LIGHT_ISOPHASE,
    LIGHT_MORSE
} light_kind_t;

// The colours, a bit each
constexpr uint8_t LIGHT_WHITE = 1;
constexpr uint8_t LIGHT_RED = 2;
constexpr uint8_t LIGHT_GREEN = 4;
constexpr uint8_t LIGHT_YELLOW = 8;
constexpr uint8_t LIGHT_BLUE = 16;

// The most groups of one character, as Fl(2+1+1), and the most characters of one place
constexpr uint8_t LIGHT_MOST_GROUPS = 4;
constexpr uint8_t LIGHT_MOST_PARTS = 4;

typedef struct light_character_t {
    light_kind_t kind = LIGHT_UNKNOWN;
    bool alternating = false;
    uint8_t groups[LIGHT_MOST_GROUPS] = {};     // The flashes, or eclipses, of each group: Fl(3+1) is 3 and 1
    uint8_t groupCount = 0;                     // 0 for none given: one flash at a time, or a quick light continuous
    uint8_t colours = 0;                        // LIGHT_WHITE ...; 0 unknown
    float period = 0;                           // Seconds; 0 unknown
    float range = 0;                            // Nautical miles, the greatest of its sectors; 0 unknown
} light_character_t;

/*
 * The characters of a description, at most capacity; their count. A part that does not read as a character, as a
 * cardinal mark's words before it, is skipped; a description of none gives 0
 */
uint8_t parse_light_characters(const char *description, light_character_t *characters, uint8_t capacity);

// The flashes of a character in one period: 3+1 is 4, none given 1
uint8_t light_flashes(const light_character_t &character);

/*
 * How a light seen matches a light charted: LIGHT_MATCH when the kind, the grouping, the colour and the period agree,
 * the period within 1 s or 10%; LIGHT_NEAR when one of them is a near miss and the rest agree: the same flashes
 * grouped otherwise (Fl(4) and Fl(3+1), Formentor and Punta Nati), or the period within 2 s or 25%; else LIGHT_NO_MATCH.
 * What the navigator did not give, colour or period, is not held against a light
 */
typedef enum : uint8_t { LIGHT_NO_MATCH = 0, LIGHT_NEAR, LIGHT_MATCH } light_match_t;

light_match_t match_light(const light_character_t &seen, const light_character_t &charted);

// The best match of a place's characters, from its description
light_match_t match_description(const light_character_t &seen, const char *description, float *range);

#endif //NAVIPUTER_LIGHT_CHARACTER_H
