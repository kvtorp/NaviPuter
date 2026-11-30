#include "body_index.h"
#include "ephemeris_files.h"

BodyIndexFile BodyIndex = BodyIndexFile(INDEX_HEAVENLY_BODY);


// ************** BodyIndexFile

void BodyIndexFile::initialise() {
    Index::initialise();

    if (getState() != RecordState::Synced) {
        LOG_STATUS("Body index could not be opened, rebuilding");
        rebuild();
        return;
    }

    if (getVertexCount() < BODY_INDEX_MINIMUM_VERTICES) {
        LOG_STATUS("Body index has %lu vertices, a complete index at least %lu, rebuilding",
                   (unsigned long) getVertexCount(), (unsigned long) BODY_INDEX_MINIMUM_VERTICES);
        rebuild();
        return;
    }
}

void BodyIndexFile::rebuild() {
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
            LOG_ERROR("ER0366", "Star catalogue record %d could not be read", i);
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
            LOG_ERROR("ER0370", "Solar catalogue record %d could not be read", i);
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
