#include "body_index.h"
#include <ephemeris_files.h>

BodyIndexFile BodyIndex = BodyIndexFile(INDEX_HEAVENLY_BODY);


// ************** BodyIndexFile

void BodyIndexFile::initialise() {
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
    const int fileDescriptor = open(ASTRO_STAR_CATALOGUE, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0388", "No star catalogue to count");
        return 0;
    }

    const uint32_t count = wrapCountStars(fileDescriptor);
    close(fileDescriptor);

    return count;
}

uint32_t BodyIndexFile::wrapCountStars(const int fileDescriptor) {
    StarCatalogueHeader catalogueHeader = StarCatalogueHeader();
    catalogueHeader.setFileDescriptor(fileDescriptor);
    catalogueHeader.read();

    if (catalogueHeader.getState() != RecordState::Synced) {
        // TODO self-heal (info/verification-and-integrity.md): header bad: count from another copy, and heal this one
        LOG_ERROR("ER0389", "Star catalogue header could not be read to count");
        return 0;
    }

    if (catalogueHeader.getFileType() != FILE_TYPE_STAR_CATALOGUE) {
        LOG_ERROR("ER0390", "Star catalogue file is not a star catalogue, not counted");
        return 0;
    }

    return catalogueHeader.getNumStars();
}

uint32_t BodyIndexFile::countSolarBodies() {
    const int fileDescriptor = open(ASTRO_SOLAR_SYSTEM_CATALOGUE, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0391", "No solar system catalogue to count");
        return 0;
    }

    const uint32_t count = wrapCountSolarBodies(fileDescriptor);
    close(fileDescriptor);

    return count;
}

uint32_t BodyIndexFile::wrapCountSolarBodies(const int fileDescriptor) {
    SolarCatalogHeader solarHeader = SolarCatalogHeader();
    SolarCatalogBody solarBody = SolarCatalogBody();

    solarHeader.setFileDescriptor(fileDescriptor);
    solarBody.setFileDescriptor(fileDescriptor);

    solarHeader.read();

    if (solarHeader.getState() != RecordState::Synced) {
        // TODO self-heal (info/verification-and-integrity.md): header bad: count from another copy, and heal this one
        LOG_ERROR("ER0392", "Solar catalogue header could not be read to count");
        return 0;
    }

    if (solarHeader.getFileType() != FILE_TYPE_SOLAR_CATALOGUE) {
        LOG_ERROR("ER0393", "Solar catalogue file is not a solar catalogue, not counted");
        return 0;
    }

    const int numberOfBodies = solarHeader.getNumObjects();
    uint32_t count = 0;

    for (int i = 0; i < numberOfBodies; i++) {
        solarBody.reset();
        solarBody.readNext();

        // A record that is bad or out of place counts, as its use is unknown: the index will not match, and says so
        const bool sound = solarBody.getState() == RecordState::Synced && solarBody.getBodyIndex() == i;

        count += !sound || solarBody.getUsed() != 0 ? 1 : 0;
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
    const int fileDescriptor = open(ASTRO_STAR_CATALOGUE, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0363", "No star catalogue");
        return false;
    }

    const bool result = wrapAddStars(fileDescriptor);
    close(fileDescriptor);

    return result;
}

bool BodyIndexFile::wrapAddStars(const int fileDescriptor) {
    StarCatalogueHeader catalogueHeader = StarCatalogueHeader();
    StarCatalogueRecord catalogueRecord = StarCatalogueRecord();

    catalogueHeader.setFileDescriptor(fileDescriptor);
    catalogueRecord.setFileDescriptor(fileDescriptor);

    catalogueHeader.read();

    if (catalogueHeader.getState() != RecordState::Synced) {
        // TODO self-heal (info/verification-and-integrity.md): header bad: build from another copy, and heal this one from it
        LOG_ERROR("ER0364", "Star catalogue header could not be read");
        return false;
    }

    if (catalogueHeader.getFileType() != FILE_TYPE_STAR_CATALOGUE) {
        LOG_ERROR("ER0365", "Star catalogue file is not a star catalogue");
        return false;
    }

    const int numberOfStars = catalogueHeader.getNumStars();

    for (int i = 0; i < numberOfStars; i++) {
        catalogueRecord.reset();
        catalogueRecord.readNext();

        if (catalogueRecord.getState() != RecordState::Synced) {
            // One unreadable star is left out; the rest are still worth having
            // TODO self-heal (info/verification-and-integrity.md): take this record from another copy, and heal this one by rebasing it
            LOG_ERROR("ER0366", "Star catalogue record %d could not be read", i);
            continue;
        }

        // A record carries its own position, so one that is sound but in the wrong place is caught here
        if (catalogueRecord.getStarIndex() != i) {
            // TODO self-heal (info/verification-and-integrity.md): take this record from another copy, and heal this one by rebasing it
            LOG_ERROR("ER0386", "Star catalogue record %d holds star %u", i, (unsigned) catalogueRecord.getStarIndex());
            continue;
        }

        add(catalogueRecord.getStarName(), STAR(catalogueRecord.getStarIndex()));
    }

    return true;
}

bool BodyIndexFile::addSolarBodies() {
    const int fileDescriptor = open(ASTRO_SOLAR_SYSTEM_CATALOGUE, O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0367", "No solar system catalogue");
        return false;
    }

    const bool result = wrapAddSolarBodies(fileDescriptor);
    close(fileDescriptor);

    return result;
}

bool BodyIndexFile::wrapAddSolarBodies(const int fileDescriptor) {
    SolarCatalogHeader solarHeader = SolarCatalogHeader();
    SolarCatalogBody solarBody = SolarCatalogBody();

    solarHeader.setFileDescriptor(fileDescriptor);
    solarBody.setFileDescriptor(fileDescriptor);

    solarHeader.read();

    if (solarHeader.getState() != RecordState::Synced) {
        // TODO self-heal (info/verification-and-integrity.md): header bad: build from another copy, and heal this one from it
        LOG_ERROR("ER0368", "Solar catalogue header could not be read");
        return false;
    }

    if (solarHeader.getFileType() != FILE_TYPE_SOLAR_CATALOGUE) {
        LOG_ERROR("ER0369", "Solar catalogue file is not a solar catalogue");
        return false;
    }

    const int numberOfBodies = solarHeader.getNumObjects();

    for (int i = 0; i < numberOfBodies; i++) {
        solarBody.reset();
        solarBody.readNext();

        if (solarBody.getState() != RecordState::Synced) {
            // TODO self-heal (info/verification-and-integrity.md): take this record from another copy, and heal this one by rebasing it
            LOG_ERROR("ER0370", "Solar catalogue record %d could not be read", i);
            continue;
        }

        // A record carries its own position, so one that is sound but in the wrong place is caught here
        if (solarBody.getBodyIndex() != i) {
            // TODO self-heal (info/verification-and-integrity.md): take this record from another copy, and heal this one by rebasing it
            LOG_ERROR("ER0387", "Solar catalogue record %d holds body %u", i, (unsigned) solarBody.getBodyIndex());
            continue;
        }

        // Bodies not in use are left out of the index
        if (solarBody.getUsed() == 0) {
            continue;
        }

        add(solarBody.getName(), SOLAR(solarBody.getBodyIndex()));
    }

    return true;
}
