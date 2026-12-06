#include "body_index.h"
#include <ephemeris_files.h>
#include <ram_files.h>
#include <fcntl.h>
#include <string.h>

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

// Whether two files hold the same bytes; false if either cannot be read
static bool wrap_same(const int a, const int b) {
    static uint8_t bufferA[256];
    static uint8_t bufferB[256];

    while (true) {
        const ssize_t readA = read(a, bufferA, sizeof(bufferA));
        const ssize_t readB = read(b, bufferB, sizeof(bufferB));

        if (readA != readB || readA < 0) {
            return false;
        }

        if (readA == 0) {
            return true;
        }

        if (memcmp(bufferA, bufferB, readA) != 0) {
            return false;
        }
    }
}

static bool files_same(const char *pathA, const char *pathB) {
    const int a = open(pathA, O_RDONLY);
    const int b = a >= 0 ? open(pathB, O_RDONLY) : -1;
    const bool same = b >= 0 && wrap_same(a, b);

    if (a >= 0) {
        close(a);
    }

    if (b >= 0) {
        close(b);
    }

    return same;
}

// From one file into another made afresh, in a row: appended, the only write LittleFS makes cheaply
static bool wrap_copy(const int from, const int to) {
    static uint8_t buffer[1024];
    ssize_t readBytes = 0;
    bool written = true;

    while (written && (readBytes = read(from, buffer, sizeof(buffer))) > 0) {
        written = write(to, buffer, readBytes) == readBytes;
    }

    return written && readBytes == 0 && fsync(to) == 0;
}

// A file copied whole over another, made afresh
static bool copy_whole(const char *fromPath, const char *toPath) {
    if (file_exists(toPath)) {
        unlink(toPath);
    }

    const int from = open(fromPath, O_RDONLY);
    const int to = from >= 0 ? open(toPath, O_RDWR | O_CREAT | O_EXCL, 0666) : -1;
    const bool copied = to >= 0 && wrap_copy(from, to);

    if (from >= 0) {
        close(from);
    }

    if (to >= 0) {
        close(to);
    }

    return copied;
}

bool BodyIndexFile::keepFlashCopy() {
    const bool same = card_mounted() && files_same(INDEX_HEAVENLY_BODY, INDEX_HEAVENLY_BODY_FLASH);

    if (!card_mounted() || same) {
        return same;
    }

    const bool copied = copy_whole(INDEX_HEAVENLY_BODY, INDEX_HEAVENLY_BODY_FLASH);

    // A copy cut short does not match the catalogues: rebuilt in the flash, or copied again at the next start
    if (!copied) {
        LOG_ERROR("ER1404", "Body index: the card's could not be copied to the flash, %s", INDEX_HEAVENLY_BODY_FLASH);
        return false;
    }

    LOG_STATUS("Body index: the card's copied to the flash, for a start without the card");
    return true;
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

// The body index while it is built in memory
static const char *RAM_BODY_INDEX = "/ram/body.idx";

void BodyIndexFile::rebuild(const uint32_t expectedMatches) {
    const unsigned long start = micros();
    const bool builtInMemory = rebuildInMemory();

    if (!builtInMemory) {
        LOG_STATUS("Body index: not built in memory, built in its file instead");
        rebuildInPlace();
    }

    LOG_STATUS("Body index rebuilt %s in %lu us", builtInMemory ? "in memory" : "in place", micros() - start);

    // Not rebuilt again: a mismatch that a rebuild does not cure, such as a damaged catalogue or two names that read
    // the same, would only repeat. The index is used as it is
    if (getMatchCount() != expectedMatches) {
        // TODO self-heal (info/verification-and-integrity.md): flag the body index for the file manager's repair
        LOG_ERROR("ER0394", "Body index rebuilt with %lu names, the catalogues have %lu",
                  (unsigned long) getMatchCount(), (unsigned long) expectedMatches);
        return;
    }
}

bool BodyIndexFile::rebuildInMemory() {
    const char *target = getFileName();
    const bool begun = ram_files_begin();

    if (!begun) {
        return false;
    }

    // A new, empty index in memory, every name added to it there
    setFileName(RAM_BODY_INDEX);
    startEmpty();
    closeFile();
    openFile(true);

    const bool opened = getState() == RecordState::Synced;

    // Nothing to sync in memory: on the PC, where /ram is a folder, every sync costs
    if (opened) {
        syncEachWrite(false);
        wrapRebuild();
        closeFile();
        syncEachWrite(true);
    }

    // Written out in a row where it belongs, then read afresh from there
    const bool built = opened && !ram_files_out_of_memory();
    const bool written = built && copy_whole(RAM_BODY_INDEX, target);
    ram_files_end();
    setFileName(target);
    Index::initialise();

    if (built && !written) {
        LOG_ERROR("ER1405", "Body index: built in memory, but not written to %s", target);
    }

    return written && getState() == RecordState::Synced;
}

void BodyIndexFile::rebuildInPlace() {
    /*
     * Builds on what Index::initialise() left: an index that did not load cleanly was replaced by an empty one there,
     * and an incomplete but sound index is completed, as adding a name that is already present changes nothing.
     */
    openFile(true);

    if (getState() != RecordState::Synced) {
        LOG_ERROR("ER0361", "Body index could not be opened for writing");
        return;
    }

    // Synced once, when closed
    syncEachWrite(false);
    wrapRebuild();
    closeFile();
    syncEachWrite(true);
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
