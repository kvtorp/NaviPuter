#include "light_character.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// The characters as the charts write them, the longer before those they begin with
typedef struct character_name_t {
    const char *text;
    light_kind_t kind;
} character_name_t;

static const character_name_t CHARACTER_NAMES[] = {
    { "IVQ", LIGHT_QUICK }, { "IUQ", LIGHT_QUICK }, { "IQ", LIGHT_QUICK }, { "VQ", LIGHT_QUICK },
    { "UQ", LIGHT_QUICK }, { "LFl", LIGHT_LONG_FLASHING }, { "FFl", LIGHT_FLASHING }, { "Iso", LIGHT_ISOPHASE },
    { "Oc", LIGHT_OCCULTING }, { "Fl", LIGHT_FLASHING }, { "Mo", LIGHT_MORSE }, { "Q", LIGHT_QUICK },
    { "F", LIGHT_FIXED },
};

typedef struct colour_name_t {
    const char *text;
    uint8_t bit;
} colour_name_t;

// Orange, violet and amber are read past, as no choice of the navigator's names them
static const colour_name_t COLOUR_NAMES[] = {
    { "Bu", LIGHT_BLUE }, { "Or", 0 }, { "Vi", 0 }, { "Am", 0 }, { "W", LIGHT_WHITE }, { "R", LIGHT_RED },
    { "G", LIGHT_GREEN }, { "Y", LIGHT_YELLOW },
};

static bool starts(const char *text, const char *with) {
    return strncmp(text, with, strlen(with)) == 0;
}

// The character's name at text, and past it; false if none is there
static bool read_kind(const char **text, light_kind_t *kind) {
    for (const character_name_t &name : CHARACTER_NAMES) {
        if (starts(*text, name.text)) {
            *kind = name.kind;
            *text += strlen(name.text);
            return true;
        }
    }

    return false;
}

// The groups in brackets, as (3+1); a group of letters, as Morse's (U), counts as none. Past the brackets
static void read_groups(const char **text, light_character_t *character) {
    if (**text != '(') {
        return;
    }

    const char *at = *text + 1;

    while (*at != ')' && *at != 0) {
        const bool digit = *at >= '0' && *at <= '9';

        if (digit && character->groupCount < LIGHT_MOST_GROUPS) {
            char *end = nullptr;
            const long flashes = strtol(at, &end, 10);
            character->groups[character->groupCount++] = (uint8_t) (flashes > 255 ? 255 : flashes);
            at = end;
            continue;
        }

        at++;
    }

    *text = *at == ')' ? at + 1 : at;
}

static void read_colours(const char **text, light_character_t *character) {
    bool more = true;

    while (more) {
        more = false;

        for (const colour_name_t &colour : COLOUR_NAMES) {
            if (starts(*text, colour.text)) {
                character->colours |= colour.bit;
                *text += strlen(colour.text);
                more = true;
                break;
            }
        }
    }
}

// After the dot: the period, 20s, the height, 35m, and the ranges, 22/18/17M, the greatest kept
static void read_numbers(const char *text, const char *end, light_character_t *character) {
    const char *at = text;

    while (at < end) {
        char *after = nullptr;
        const float value = strtof(at, &after);

        if (after == at) {
            at++;
            continue;
        }

        if (*after == 's') {
            character->period = value;
        } else if (*after == 'M' || *after == '/') {
            character->range = value > character->range ? value : character->range;
        }

        at = after;
    }
}

// Whether a character's name may end at c: a group, a colour, the dot, a composite's plus, or the word's end
static bool ends_name(const char c) {
    return c == '(' || c == '.' || c == '+' || c == ' ' || c == 0 || c == 'W' || c == 'R' || c == 'G' || c == 'Y' ||
           c == 'B' || c == 'O' || c == 'V' || c == 'A';
}

// One character, a word of the description between text and end: false if it is not one
static bool parse_word(const char *text, const char *end, light_character_t *character) {
    *character = light_character_t();
    const char *at = text;

    if (starts(at, "Al.")) {
        character->alternating = true;
        at += 3;
    }

    if (!read_kind(&at, &character->kind) || !ends_name(*at)) {
        return false;
    }

    // A composite, as Q+LFl for a south cardinal: the first is what is seen most
    light_kind_t later = LIGHT_UNKNOWN;

    while (*at == '+' && read_kind(&(++at), &later)) {
    }

    read_groups(&at, character);

    // Or written the charts' way, Q(6)+LFl: the composite's second after the groups
    light_character_t past;

    while (*at == '+' && read_kind(&(++at), &later)) {
        read_groups(&at, &past);
    }

    read_colours(&at, character);

    if (*at == '.') {
        read_numbers(at + 1, end, character);
    }

    return true;
}

// One part of a description, between text and end: its first word that is a character, as words before it may say
// what the place is (Aero, N card buoy) and the Admiralty number may follow it. False if none is
static bool parse_one(const char *text, const char *end, light_character_t *character) {
    const char *word = text;

    while (word < end) {
        const char *space = word;

        while (space < end && *space != ' ') {
            space++;
        }

        if (parse_word(word, space, character)) {
            return true;
        }

        word = space + 1;
    }

    return false;
}

uint8_t parse_light_characters(const char *description, light_character_t *characters, const uint8_t capacity) {
    uint8_t count = 0;
    const char *at = description;

    while (*at != 0 && count < capacity) {
        const char *joint = strstr(at, " + ");
        const char *end = joint != nullptr ? joint : at + strlen(at);
        const bool read = parse_one(at, end, &characters[count]);
        count += read ? 1 : 0;

        at = joint != nullptr ? joint + 3 : end;
    }

    return count;
}

uint8_t light_flashes(const light_character_t &character) {
    uint32_t flashes = 0;

    for (uint8_t n = 0; n < character.groupCount; n++) {
        flashes += character.groups[n];
    }

    return (uint8_t) (character.groupCount == 0 ? 1 : flashes > 255 ? 255 : flashes);
}

static bool same_groups(const light_character_t &a, const light_character_t &b) {
    if (light_flashes(a) != light_flashes(b)) {
        return false;
    }

    // One flash given or none is the same: Fl and Fl(1)
    if (light_flashes(a) == 1) {
        return true;
    }

    bool same = a.groupCount == b.groupCount;

    for (uint8_t n = 0; same && n < a.groupCount; n++) {
        same = a.groups[n] == b.groups[n];
    }

    return same;
}

// Within 1 s or 10% the period is the same; within 2 s or 25%, a near miss; else not
static light_match_t period_match(const float seen, const float charted) {
    if (!(seen > 0) || !(charted > 0)) {
        return LIGHT_MATCH;
    }

    const float off = fabsf(seen - charted);
    const bool close = off <= 1.0f || off <= 0.10f * charted;
    const bool near = off <= 2.0f || off <= 0.25f * charted;

    return close ? LIGHT_MATCH : near ? LIGHT_NEAR : LIGHT_NO_MATCH;
}

light_match_t match_light(const light_character_t &seen, const light_character_t &charted) {
    if (seen.kind != charted.kind) {
        return LIGHT_NO_MATCH;
    }

    const bool colour = seen.colours == 0 || charted.colours == 0 || (seen.colours & charted.colours) != 0;

    if (!colour) {
        return LIGHT_NO_MATCH;
    }

    // A fixed light has nothing more to tell it by
    if (seen.kind == LIGHT_FIXED) {
        return LIGHT_MATCH;
    }

    const bool sameFlashes = light_flashes(seen) == light_flashes(charted);
    const bool grouped = sameFlashes && same_groups(seen, charted);
    const light_match_t period = period_match(seen.period, charted.period);

    if (!sameFlashes || period == LIGHT_NO_MATCH) {
        return LIGHT_NO_MATCH;
    }

    // One near miss at a time: grouped otherwise, or the period a little off
    const uint8_t misses = (grouped ? 0 : 1) + (period == LIGHT_NEAR ? 1 : 0);
    return misses == 0 ? LIGHT_MATCH : misses == 1 ? LIGHT_NEAR : LIGHT_NO_MATCH;
}

light_match_t match_description(const light_character_t &seen, const char *description, float *range) {
    light_character_t characters[LIGHT_MOST_PARTS];
    const uint8_t count = parse_light_characters(description, characters, LIGHT_MOST_PARTS);
    light_match_t best = LIGHT_NO_MATCH;
    *range = 0;

    for (uint8_t n = 0; n < count; n++) {
        const light_match_t match = match_light(seen, characters[n]);
        *range = characters[n].range > *range ? characters[n].range : *range;
        best = match > best ? match : best;
    }

    return best;
}
