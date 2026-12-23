#include "collections.h"
#include <string.h>

static Collection *inUse[COLLECTION_COUNT] = {};

Collection &collection(const uint8_t number) {
    // A number of no collection is a fault of the code: the first stands in, so that nothing reads out of bounds
    const uint8_t taken = number < COLLECTION_COUNT ? number : 0;

    if (number >= COLLECTION_COUNT) {
        LOG_ERROR("ER1804", "No collection %u, of %u", (unsigned) number, (unsigned) COLLECTION_COUNT);
    }

    if (inUse[taken] == nullptr) {
        const collection_files_t &files = COLLECTIONS[taken];
        inUse[taken] = new Collection(files.label, files.places, files.index, files.locationIndex, files.locationLists);
    }

    return *inUse[taken];
}

void collections_done() {
    for (Collection *&used : inUse) {
        if (used != nullptr) {
            used->close();
            delete used;
            used = nullptr;
        }
    }
}

Collection &lights() {
    return collection(COLLECTION_LIGHTS);
}

void lights_done() {
    collections_done();
}

static uint32_t places_records(const CollectionHeader &header) {
    return header.getNumSlots();
}

static uint32_t index_records(const CollectionIndexHeader &header) {
    return header.getVertexCount();
}

static uint32_t location_index_records(const LocationIndexHeader &header) {
    return header.getVertexCount();
}

static uint32_t location_lists_records(const LocationListsHeader &header) {
    return header.getEntryCount();
}


// ************** The index

CollectionIndex::CollectionIndex(const char *name)
    : Index(nullptr), file(name, FILE_TYPE_BACKGROUND_INDEX, CollectionIndexRecord::bufferLength, index_records) { }

void CollectionIndex::openFile(bool) {
    // A copy that cannot be read is reported by the data file; looking up then finds nothing
    file.openAny();
}

void CollectionIndex::closeFile() {
    file.close();
}

uint32_t CollectionIndex::names() {
    const bool opened = file.openAny();
    const uint32_t count = opened ? file.header.getMatchCount() : 0;
    file.close();

    return count;
}

bool CollectionIndex::readVertex(IndexVertex &target, const uint32_t number) {
    const RecordState read = file.read(target, [number](const CollectionIndexHeader &header) -> uint32_t {
        return number < header.getVertexCount() ? number : NOT_IN_COPY;
    });

    return read == RecordState::Synced;
}


// ************** The collection

Collection::Collection(const char *label, const char *file, const char *indexFile, const char *locationIndexFile,
                       const char *locationListsFile)
    : name(label), places(file, FILE_TYPE_BACKGROUND_WAYPOINTS, CollectionRecord::bufferLength, places_records),
      // Without a name index, one of no file, never opened
      named(indexFile != nullptr), index(indexFile != nullptr ? indexFile : ""),
      locationIndex(locationIndexFile, FILE_TYPE_BACKGROUND_LOCATION_INDEX, LocationIndexRecord::bufferLength,
                    location_index_records),
      locationLists(locationListsFile, FILE_TYPE_BACKGROUND_LOCATION_LISTS, LocationListsRecord::bufferLength,
                    location_lists_records) { }

bool Collection::present() {
    const bool opened = card_mounted() && places.openAny();
    places.close();

    return opened;
}

uint32_t Collection::count() {
    const bool opened = card_mounted() && places.openAny();
    const uint32_t slots = opened ? places.header.getNumSlots() : 0;
    places.close();

    return slots;
}

bool Collection::get(const uint32_t slot, waypoint_t *waypoint, const bool keepOpen) {
    CollectionRecord record;

    if (!card_mounted()) {
        return false;
    }

    const RecordState read = places.read(record, [slot](const CollectionHeader &header) -> uint32_t {
        return slot < header.getNumSlots() ? slot : NOT_IN_COPY;
    });

    if (!keepOpen) {
        places.close();
    }

    if (read != RecordState::Synced) {
        LOG_ERROR("ER1801", "%s: slot %lu could not be read from any copy", name, (unsigned long) slot);
        return false;
    }

    waypoint_from_record(record, waypoint);
    return true;
}

index_result_t Collection::lookup(const lookup_seq &typed) {
    return named && card_mounted() ? index.lookup(typed) : index_result_t();
}

void Collection::autocomplete(file_string *typed) {
    if (named && card_mounted()) {
        index.autocomplete(typed);
    }
}

// One vertex of the location index, from the first copy holding it sound
static bool read_vertex(DataFile<LocationIndexHeader> &file, LocationIndexRecord &vertex, const uint32_t number) {
    return file.read(vertex, [number](const LocationIndexHeader &header) -> uint32_t {
        return number < header.getVertexCount() ? number : NOT_IN_COPY;
    }) == RecordState::Synced;
}

bool Collection::locationPath(const file_string &hash, const uint8_t listedFrom, location_path_t *path) {
    *path = location_path_t();
    path->listedFrom = listedFrom;
    LocationIndexRecord vertex;
    const bool rootRead = card_mounted() && locationIndex.openAny() && read_vertex(locationIndex, vertex, 0);

    // Down the tree by the hash's characters, from the root, as far as the index has its cells
    for (int length = 1; rootRead && length < NEARBY_LEVELS && hash.buffer[length - 1] != 0; length++) {
        const uint8_t edge = Index::getIndexEdge(hash.buffer[length - 1]);
        const uint32_t cell = edge < BACKGROUND_LOCATION_INDEX_EDGES ? vertex.getNext(edge) : 0;

        if (cell == 0) {
            break;
        }

        // Shorter than the collection is listed from, a cell on the way holds no list; from there on, each holds one
        const bool listed = length >= listedFrom;

        if (!read_vertex(locationIndex, vertex, cell) || ((vertex.getFlags() & 1) != 0) != listed) {
            LOG_ERROR("ER1802", "%s: the location index's cell %lu could not be read, or %s", name,
                      (unsigned long) cell, listed ? "holds no list" : "holds a list too short");
            break;
        }

        path->deepest = length;

        if (!listed) {
            continue;
        }

        path->first[length] = vertex.getValue();
        path->length[length] = vertex.getFlags() >> 1;
    }

    locationIndex.close();
    return rootRead;
}

bool Collection::runEntry(const uint32_t entry, uint32_t *slot, bool *last) {
    LocationListsRecord record;

    const RecordState read = card_mounted() ? locationLists.read(record, [entry](const LocationListsHeader &header)
            -> uint32_t { return entry < header.getEntryCount() ? entry : NOT_IN_COPY; }) : RecordState::Corrupt;

    if (read != RecordState::Synced) {
        LOG_ERROR("ER1803", "%s: entry %lu of the location lists could not be read from any copy", name,
                  (unsigned long) entry);
        return false;
    }

    *slot = record.getValue();
    *last = (record.getFlags() & 1) != 0;
    return true;
}

bool Collection::repairPlaces(const uint8_t copy) {
    CollectionRecord record;

    return places.repair(copy, record, DataFile<CollectionHeader>::sameHeader);
}

bool Collection::repairIndex(const uint8_t copy) {
    CollectionIndexRecord record;

    return named && index.file.repair(copy, record, DataFile<CollectionIndexHeader>::sameHeader);
}

bool Collection::repairLocationIndex(const uint8_t copy) {
    LocationIndexRecord record;

    return locationIndex.repair(copy, record, DataFile<LocationIndexHeader>::sameHeader);
}

bool Collection::repairLocationLists(const uint8_t copy) {
    LocationListsRecord record;

    return locationLists.repair(copy, record, DataFile<LocationListsHeader>::sameHeader);
}

bool Collection::repairLocationIndexHeaderCopies(const uint8_t copy) {
    return locationIndex.repairHeaderCopies(copy);
}

bool Collection::repairLocationListsHeaderCopies(const uint8_t copy) {
    return locationLists.repairHeaderCopies(copy);
}

bool Collection::repairPlacesHeaderCopies(const uint8_t copy) {
    return places.repairHeaderCopies(copy);
}

bool Collection::repairIndexHeaderCopies(const uint8_t copy) {
    return named && index.file.repairHeaderCopies(copy);
}

void Collection::close() {
    places.close();
    index.file.close();
    locationIndex.close();
    locationLists.close();
}

const char *place_mark(const uint8_t number, const char *description) {
    for (uint8_t n = 0; n < DESCRIPTION_ICON_COUNT; n++) {
        const description_icon_t &icon = DESCRIPTION_ICONS[n];
        const size_t length = strlen(icon.words);
        const bool begins = icon.collection == number && strncmp(description, icon.words, length) == 0;

        if (begins && (description[length] == ' ' || description[length] == ' ')) {
            return icon.mark;
        }
    }

    return COLLECTIONS[number].mark;
}
