//
// The index of heavenly body names, built here from the catalogues
//

#ifndef NAVIPUTER_BODY_INDEX_H
#define NAVIPUTER_BODY_INDEX_H
#include <index.h>

static const char *INDEX_HEAVENLY_BODY PROGMEM = "/sd/navi/body.idx";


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
     * use. A solar catalogue record that cannot be read counts too, as its use is unknown: a damaged catalogue then
     * shows as an index that does not match, rather than hiding.
     */
    uint32_t countCatalogueBodies();

private:
    void rebuild(uint32_t expectedMatches);
    void wrapRebuild();

    uint32_t countStars();
    uint32_t wrapCountStars(int fileDescriptor);
    uint32_t countSolarBodies();
    uint32_t wrapCountSolarBodies(int fileDescriptor);

    bool addStars();
    bool wrapAddStars(int fileDescriptor);
    bool addSolarBodies();
    bool wrapAddSolarBodies(int fileDescriptor);
};


extern BodyIndexFile BodyIndex;

#endif //NAVIPUTER_BODY_INDEX_H
