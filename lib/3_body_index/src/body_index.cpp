#include "body_index.h"
#include <ephemeris_files.h>

BodyIndexFile BodyIndex = BodyIndexFile(INDEX_HEAVENLY_BODY);


// ************** BodyIndexFile

const char *body_index_path() {
    return card_mounted() ? INDEX_HEAVENLY_BODY : INDEX_HEAVENLY_BODY_FLASH;
}

void BodyIndexFile::initialise() {
    // The navigator's index follows the medium in use; another, such as the self test's, keeps its own
    const bool navigators = this == &BodyIndex;

    if (navigators) {
        setFileName(body_index_path());
    }

    Index::initialise();

    const uint32_t expectedMatches = countCatalogueBodies();

    if (getState() != RecordState::Synced) {
        LOG_STATUS("Body index could not be opened, rebuilding");
        rebuildAndCheck(expectedMatches);
        return;
    }

    if (getMatchCount() != expectedMatches) {
        LOG_STATUS("Body index holds %lu names, the catalogues %lu, rebuilding", (unsigned long) getMatchCount(),
                   (unsigned long) expectedMatches);
        rebuildAndCheck(expectedMatches);
        return;
    }
}

uint32_t BodyIndexFile::countCatalogueBodies() {
    return countStars() + countSolarBodies();
}

bool BodyIndexFile::keepFlashCopy() {
    return card_mounted() && Index::keepCopy(INDEX_HEAVENLY_BODY, INDEX_HEAVENLY_BODY_FLASH);
}

uint32_t BodyIndexFile::countStars() {
    return starNames.countStars();
}

uint32_t BodyIndexFile::countSolarBodies() {
    const uint32_t numberOfBodies = starNames.countSolarBodies();
    SolarCatalogBody solarBody = SolarCatalogBody();
    uint32_t count = 0;

    for (uint32_t i = 0; i < numberOfBodies; i++) {
        // A record that no copy holds sound counts, as its use is unknown: the index will not match, and says so
        const bool found = starNames.readSolarBody(i, solarBody);

        count += !found || solarBody.getUsed() != 0 ? 1 : 0;
    }

    return count;
}

void BodyIndexFile::rebuildAndCheck(const uint32_t expectedMatches) {
    const unsigned long start = micros();
    const bool builtInMemory = rebuild();

    LOG_STATUS("Body index rebuilt %s in %lu us", builtInMemory ? "in memory" : "in place", micros() - start);

    // Not rebuilt again: a mismatch that a rebuild does not cure, such as a damaged catalogue or two names that read
    // the same, would only repeat. The index is used as it is
    if (getMatchCount() != expectedMatches) {
        // A warning, not damage (the user, 2026-12-23): the index is made from the catalogues, so the cause is in them,
        // which the file check reads and repairs; marking the index would only rebuild it to the same count
        LOG_ERROR("ER0394", "Body index rebuilt with %lu names, the catalogues have %lu",
                  (unsigned long) getMatchCount(), (unsigned long) expectedMatches);
    }
}

bool BodyIndexFile::addAll() {
    // Each catalogue is added on its own; a failing one does not stop the other
    const bool starsAdded = addStars();
    const bool solarBodiesAdded = addSolarBodies();

    if (!starsAdded || !solarBodiesAdded) {
        LOG_ERROR("ER0362", "Body index is incomplete: stars %s, solar system %s",
                  starsAdded ? "added" : "missing", solarBodiesAdded ? "added" : "missing");
        return false;
    }

    return true;
}

bool BodyIndexFile::addStars() {
    const uint32_t numberOfStars = starNames.countStars();
    StarCatalogueRecord catalogueRecord = StarCatalogueRecord();

    if (numberOfStars == 0) {
        LOG_ERROR("ER0363", "No star catalogue");
        return false;
    }

    for (uint32_t i = 0; i < numberOfStars; i++) {
        // A star that no copy holds sound is left out (logged where it was read); the rest are still worth having
        const bool found = starNames.readStar(i, catalogueRecord);

        if (!found) {
            continue;
        }

        add(catalogueRecord.getStarName(), STAR(i));
    }

    return true;
}

bool BodyIndexFile::addSolarBodies() {
    const uint32_t numberOfBodies = starNames.countSolarBodies();
    SolarCatalogBody solarBody = SolarCatalogBody();

    if (numberOfBodies == 0) {
        LOG_ERROR("ER0367", "No solar system catalogue");
        return false;
    }

    for (uint32_t i = 0; i < numberOfBodies; i++) {
        const bool found = starNames.readSolarBody(i, solarBody);

        // Bodies not in use are left out of the index, and so is one that no copy holds sound
        if (!found || solarBody.getUsed() == 0) {
            continue;
        }

        add(solarBody.getName(), SOLAR(i));
    }

    return true;
}
