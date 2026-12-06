//
// The index of heavenly body names, built here from the catalogues
//

#ifndef NAVIPUTER_BODY_INDEX_H
#define NAVIPUTER_BODY_INDEX_H
#include <index.h>

static const char *INDEX_HEAVENLY_BODY PROGMEM = "/sd/navi/body.idx";
static const char *INDEX_HEAVENLY_BODY_FLASH PROGMEM = "/flash/navi/body.idx";

/*
 * Where the body index is read: on the card, else, in flash-only mode, in the flash. It is distilled from the
 * catalogues, and rebuilt wherever it is missing or does not match them (info/file-hardening.md). The flash keeps a
 * copy of the card's, copied whole when it differs: built in the flash it takes minutes, as LittleFS rewrites the rest
 * of a file for every change in its middle, and an index is built by such changes
 */
const char *body_index_path();


/*
 * The index of heavenly body names, built from the star and solar system catalogues.
 */
class BodyIndexFile : public Index {
public:
    explicit BodyIndexFile(const char *fn) : Index(fn) { }

    // As Index::initialise; an index that cannot be opened, or whose count of matches differs from the number of
    // bodies in the catalogues, is rebuilt from the catalogues
    void initialise() override;

    /*
     * The number of names a complete index holds: every star of the star catalogue, and every solar system body in
     * use. A solar catalogue record that no copy holds sound counts too, as its use is unknown: a damaged catalogue then
     * shows as an index that does not match, rather than hiding.
     */
    uint32_t countCatalogueBodies();

    // With the card: the card's index copied whole to the flash, unless the flash holds the same. True if it does after
    bool keepFlashCopy();

private:
    /*
     * Built in memory (ram_files.h), then written out in a row where it belongs: in place, every name added changes
     * the file in its middle, which costs minutes on the flash. Where memory runs short, built in place instead: an
     * index of many more names, such as of waypoints, may not fit
     */
    void rebuild(uint32_t expectedMatches);
    bool rebuildInMemory();
    void rebuildInPlace();
    void wrapRebuild();

    uint32_t countStars();
    uint32_t countSolarBodies();

    // From the catalogues, through starNames: every record from the first copy holding it sound
    bool addStars();
    bool addSolarBodies();
};


extern BodyIndexFile BodyIndex;

#endif //NAVIPUTER_BODY_INDEX_H
