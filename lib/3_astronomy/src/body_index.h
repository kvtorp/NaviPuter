//
// The index of heavenly body names, built here from the catalogues
//

#ifndef NAVIPUTER_BODY_INDEX_H
#define NAVIPUTER_BODY_INDEX_H
#include <index.h>

static const char *INDEX_HEAVENLY_BODY PROGMEM = "/sd/navi/body.idx";


/*
 * Number of vertices in a completed body index. An index with fewer is incomplete, and is rebuilt.
 * Taken from the completed index built from the current catalogues (info/body.idx: 348 vertices, 59515 bytes).
 * A change to the catalogues changes this number; file diagnostics log the vertex count of the index on the card.
 */
constexpr uint32_t BODY_INDEX_MINIMUM_VERTICES = 348;

/*
 * The index of heavenly body names, built from the star and solar system catalogues.
 */
class BodyIndexFile : public Index {
public:
    explicit BodyIndexFile(const char *fn) : Index(fn) { }

    // As Index::initialise; an index that cannot be opened, or has fewer vertices than a completed index, is
    // deleted and rebuilt from the catalogues
    void initialise() override;

private:
    void rebuild();
    void wrapRebuild();

    bool addStars();
    bool wrapAddStars(int fileDescriptor);
    bool addSolarBodies();
    bool wrapAddSolarBodies(int fileDescriptor);
};


extern BodyIndexFile BodyIndex;

#endif //NAVIPUTER_BODY_INDEX_H
