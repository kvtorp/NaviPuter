#include "collections.h"

static Collection *lightsInUse = nullptr;

Collection &lights() {
    if (lightsInUse == nullptr) {
        lightsInUse = new Collection("Lights", FILE_NAME_BACKGROUND_WAYPOINTS, FILE_NAME_BACKGROUND_INDEX);
    }

    return *lightsInUse;
}

void lights_done() {
    if (lightsInUse != nullptr) {
        lightsInUse->close();
        delete lightsInUse;
        lightsInUse = nullptr;
    }
}

static uint32_t places_records(const CollectionHeader &header) {
    return header.getNumSlots();
}

static uint32_t index_records(const CollectionIndexHeader &header) {
    return header.getVertexCount();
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

Collection::Collection(const char *label, const char *file, const char *indexFile)
    : name(label), places(file, FILE_TYPE_BACKGROUND_WAYPOINTS, CollectionRecord::bufferLength, places_records),
      index(indexFile) { }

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
    return card_mounted() ? index.lookup(typed) : index_result_t();
}

void Collection::autocomplete(file_string *typed) {
    if (card_mounted()) {
        index.autocomplete(typed);
    }
}

bool Collection::repairPlaces(const uint8_t copy) {
    CollectionRecord record;

    return places.repair(copy, record, DataFile<CollectionHeader>::sameHeader);
}

bool Collection::repairIndex(const uint8_t copy) {
    CollectionIndexRecord record;

    return index.file.repair(copy, record, DataFile<CollectionIndexHeader>::sameHeader);
}

bool Collection::repairPlacesHeaderCopies(const uint8_t copy) {
    return places.repairHeaderCopies(copy);
}

bool Collection::repairIndexHeaderCopies(const uint8_t copy) {
    return index.file.repairHeaderCopies(copy);
}

void Collection::close() {
    places.close();
    index.file.close();
}
