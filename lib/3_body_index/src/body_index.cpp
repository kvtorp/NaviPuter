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
        rebuild(expectedMatches);
        return;
    }

    if (getMatchCount() != expectedMatches) {
        LOG_STATUS("Body index holds %lu names, the catalogues %lu, rebuilding", (unsigned long) getMatchCount(),
                   (unsigned long) expectedMatches);
        rebuild(expectedMatches);
        return;
    }
}

uint32_t BodyIndexFile::countCatalogueBodies() {
    return countStars() + countSolarBodies();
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

void BodyIndexFile::rebuild(const uint32_t expectedMatches) {
    const unsigned long start = micros();

    /*
     * Builds on what Index::initialise() left: an index that did not load cleanly was replaced by an empty one there,
     * and an incomplete but sound index is completed, as adding a name that is already present changes nothing.
     */
    openFile(true);

    if (getState() != RecordState::Synced) {
        LOG_ERROR("ER0361", "Body index could not be opened for writing");
        return;
    }

    wrapRebuild();
    closeFile();

    LOG_STATUS("Body index rebuilt in %lu us", micros() - start);

    // Not rebuilt again: a mismatch that a rebuild does not cure, such as a damaged catalogue or two names that read
    // the same, would only repeat. The index is used as it is
    if (getMatchCount() != expectedMatches) {
        // TODO self-heal (info/verification-and-integrity.md): flag the body index for the file manager's repair
        LOG_ERROR("ER0394", "Body index rebuilt with %lu names, the catalogues have %lu",
                  (unsigned long) getMatchCount(), (unsigned long) expectedMatches);
        return;
    }
}

void BodyIndexFile::wrapRebuild() {
    // Each catalogue is added on its own; a failing one does not stop the other
    const bool starsAdded = addStars();
    const bool solarBodiesAdded = addSolarBodies();

    if (!starsAdded || !solarBodiesAdded) {
        LOG_ERROR("ER0362", "Body index is incomplete: stars %s, solar system %s",
                  starsAdded ? "added" : "missing", solarBodiesAdded ? "added" : "missing");
        return;
    }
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
