#include "index.h"
#include <ram_files.h>
#include <string.h>

Index::Index(const char *fn) {
    fileName = fn;
}


/*
 * A new child of vertex, led to by edge, put in among its siblings in the order of their characters: the new vertex
 * written first, pointing at the sibling after it, then counted, then linked from the one before, or from vertex as
 * its first. A make cut short leaves a vertex nobody leads to, and the count of names short: the index is built again
 */
void Index::makeNextVertex(uint8_t edge) {
    uint32_t before = 0;
    uint32_t after = vertex.getFirst();

    while (after != 0) {
        sibling.reset();
        sibling.readAt(after);

        if (sibling.getState() != RecordState::Synced) {
            LOG_ERROR("ER0221", "Could not read a sibling to put a vertex among them");
            nextVertex.reset();
            return;
        }

        if (sibling.getEdge() > edge) {
            break;
        }

        before = after;
        after = sibling.getNextSibling();
    }

    nextVertex.reset();
    nextVertex.setVertexIndex(header.getVertexCount());
    nextVertex.setParent(vertex.getVertexIndex());
    nextVertex.setEdge(edge);
    nextVertex.setNextSibling(after);
    nextVertex.saveVertex();

    if (nextVertex.getState() != RecordState::Synced) {
        LOG_ERROR("ER0201", "Could not add vertex");
        return;
    }

    header.incrementVertexCount();

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0202", "Could not increment vertex count");
        return;
    }

    if (before == 0) {
        vertex.setFirst(nextVertex.getVertexIndex());
    } else {
        sibling.reset();
        sibling.readAt(before);
        sibling.setNextSibling(nextVertex.getVertexIndex());
    }

    if (vertex.getState() != RecordState::Synced || (before != 0 && sibling.getState() != RecordState::Synced)) {
        LOG_ERROR("ER0203", "Could not link a new vertex from its parent or sibling");
        return;
    }
}

uint32_t Index::childOf(const IndexVertex &parent, const uint8_t edge) {
    for (uint32_t at = parent.getFirst(); at != 0; at = sibling.getNextSibling()) {
        const bool read = readVertex(sibling, at);

        // In the order of their characters: past the one sought, it is not there
        if (!read || sibling.getEdge() > edge) {
            return 0;
        }

        if (sibling.getEdge() == edge) {
            return at;
        }
    }

    return 0;
}

uint8_t Index::childCount(const IndexVertex &parent) {
    const uint32_t first = parent.getFirst();

    if (first == 0) {
        return 0;
    }

    const bool read = readVertex(sibling, first);
    return !read ? 0 : sibling.getNextSibling() == 0 ? 1 : 2;
}

void Index::startEmpty() {
    // A failure leaves the header unsaved, which initialise() reports
    header.reset();
    vertex0.reset();

    // Start over in a new file: nothing of the old one is kept
    if (fileDescriptor >= 0) {
        close(fileDescriptor);
    }

    fileDescriptor = -1;

    if (file_exists(fileName)) {
        const int unlinkedIndexFile = unlink(fileName);

        if (unlinkedIndexFile != 0) {
            LOG_ERROR("ER0215", "Failed to delete index file");
            return;
        }
    }

    fileDescriptor = open_file(fileName, O_RDWR | O_CREAT | O_EXCL, 0666);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0216", "Failed to create index file");
        return;
    }

    header.setFileDescriptor(fileDescriptor);
    vertex0.setFileDescriptor(fileDescriptor);
    vertex.setFileDescriptor(fileDescriptor);
    nextVertex.setFileDescriptor(fileDescriptor);
    sibling.setFileDescriptor(fileDescriptor);

    header.setFileType();
    header.incrementVertexCount();

    vertex0.setVertexIndex(0);
    vertex0.setParent(0);
    vertex0.saveVertex();

    fsync(fileDescriptor);
}

void Index::initialise() {
    fileDescriptor = file_exists(fileName)
                         ? open_file(fileName, O_RDWR) // known to exist
                         : open_file(fileName, O_RDWR | O_CREAT | O_EXCL, 0666);

    if (fileDescriptor < 0) {
        state = RecordState::Corrupt;
        LOG_ERROR("ER0204", "Failed to open index file for RW");
        return;
    }

    header.setFileDescriptor(fileDescriptor);
    vertex0.setFileDescriptor(fileDescriptor);

    header.reset();
    vertex0.reset();

    header.read();
    vertex0.readAt(0);

    // Another file type, such as an index of an earlier layout, is started over too
    if (header.getState() != RecordState::Synced || vertex0.getState() != RecordState::Synced ||
        header.getFileType() != FILE_TYPE_INDEX) {
        LOG_ERROR("ER0205", "Index file did not load cleanly, building it");
        startEmpty();
    }

    // Closed, and forgotten: a number kept would close another file that is given it next
    close(fileDescriptor);
    fileDescriptor = -1;

    if (header.getState() != RecordState::Synced) {
        state = RecordState::Corrupt;
        LOG_ERROR("ER0206", "Index header not OK");
        return;
    } else {
    }
    if (vertex0.getState() != RecordState::Synced) {
        state = RecordState::Corrupt;
        LOG_ERROR("ER0207", "Index record not OK");
        return;
    } else {
    }

    state = RecordState::Synced;
}

RecordState Index::getState() const {
    return state;
}


lookup_seq Index::sanitise(file_string input) {
    lookup_seq result = {};

    for (int i = 0; i < 16 && input.buffer[i] != 0; i++) {
        if (isLegalCharacter(input.buffer[i])) {
            result.buffer[result.length] = getIndexEdge(input.buffer[i]);
            result.length++;
        }
    }

    return result;
}

// Whether a value is among the results already: one entry found under two keys, as a waypoint's name and its
// WP<number>, is shown once
static bool already_found(const index_result_t &result, const uint32_t value) {
    for (int n = 0; n < result.count; n++) {
        if (result.results[n] == value) {
            return true;
        }
    }

    return false;
}

index_result_t Index::lookup(file_string in) {
    return lookup(sanitise(in));
}

index_result_t Index::lookup(lookup_seq in) {
    index_result_t result = {};

    openFile();
    result = wrapLookup(in);
    closeFile();

    return result;
}

index_result_t Index::wrapLookup(lookup_seq in) {
    index_result_t result = {};
    readVertex(vertex, 0);

    for (int i = 0; i < in.length; i++) {
        const uint32_t next = childOf(vertex, in.buffer[i]);

        // Not found, return the still-empty result
        if (next == 0) {
            return result;
        }

        readVertex(vertex, next);
    }

    if (vertex.isResult()) {
        result.count = 1;
        result.results[0] = vertex.getValue();
    }

    // Along the vertices of one child each, registering any hits on the way, to the first that branches or ends
    while (result.count < 6 && childCount(vertex) == 1) {
        readVertex(vertex, vertex.getFirst());

        if (vertex.isResult() && !already_found(result, vertex.getValue())) {
            result.results[result.count] = vertex.getValue();
            result.count++;
        }
    }

    // Then the first match under each child of the branch, in the order of their characters: the next letters shown
    for (uint32_t at = vertex.getFirst(); at != 0 && result.count < 6; at = sibling.getNextSibling()) {
        const bool read = readVertex(sibling, at);

        if (!read) {
            break;
        }

        findFirstMatch(at, &result);
    }

    return result;
}

bool Index::exists(file_string in) {
    return exists(sanitise(in));
}

bool Index::exists(lookup_seq in) {
    bool result = false;

    openFile();
    result = wrapExists(in);
    closeFile();

    return result;
}

bool Index::wrapExists(lookup_seq in) {
    readVertex(vertex, 0);

    for (int i = 0; i < in.length; i++) {
        const uint32_t next = childOf(vertex, in.buffer[i]);

        // Not found
        if (next == 0) {
            return false;
        }

        readVertex(vertex, next);
    }

    return vertex.getFlags() & 1;
}

void Index::add(file_string in, uint32_t value) {
    add(sanitise(in), value);
}

void Index::add(lookup_seq in, uint32_t value) {
//    openFile(true);
    wrapAdd(in, value);
//    closeFile();
}

void Index::remove(file_string in) {
    remove(sanitise(in));
}

void Index::remove(lookup_seq in) {
    wrapRemove(in);
}

void Index::wrapRemove(const lookup_seq &in) {
    vertex.reset();
    vertex.readAt(0);

    for (int i = 0; i < in.length && vertex.getState() == RecordState::Synced; i++) {
        const uint32_t next = childOf(vertex, in.buffer[i]);

        // Not in the index: nothing to remove
        if (next == 0) {
            return;
        }

        vertex.reset();
        vertex.readAt(next);
    }

    if (vertex.getState() != RecordState::Synced || !vertex.isResult()) {
        return;
    }

    // Record first, count second, as add() does: a removal cut short leaves the count high, and the index is rebuilt
    vertex.clearValue();

    if (vertex.getState() != RecordState::Synced) {
        LOG_ERROR("ER0219", "Could not clear the value of a vertex");
        return;
    }

    header.decrementMatchCount();

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0220", "Could not decrement match count");
    }
}

bool Index::rebuild() {
    const bool builtInMemory = rebuildInMemory();

    if (!builtInMemory) {
        LOG_STATUS("Index %s: not built in memory, built in its file instead", fileName);
        rebuildInPlace();
    }

    return builtInMemory;
}

bool Index::rebuildInMemory() {
    const char *target = fileName;
    const char *slash = strrchr(target, '/');
    const int length = snprintf(memoryPath, sizeof(memoryPath), "%s/%s", RAM_FOLDER, slash != nullptr ? slash + 1
                                                                                                       : target);
    const bool begun = length > 0 && (size_t) length < sizeof(memoryPath) && ram_files_begin();

    if (!begun) {
        return false;
    }

    // A new, empty index in memory, every name added to it there; nothing to sync in memory, and on the PC, where
    // /ram is a folder, every sync costs
    fileName = memoryPath;
    startEmpty();
    closeFile();
    openFile(true);

    const bool opened = state == RecordState::Synced;

    if (opened) {
        syncEachWrite(false);
        addAll();
        closeFile();
        syncEachWrite(true);
    }

    // Written out in a row where it belongs, then read afresh from there
    const bool built = opened && !ram_files_out_of_memory();
    const bool written = built && copy_whole_file(memoryPath, target);
    ram_files_end();
    fileName = target;
    Index::initialise();

    if (built && !written) {
        LOG_ERROR("ER1405", "Index: built in memory, but not written to %s", target);
    }

    return written && state == RecordState::Synced;
}

void Index::rebuildInPlace() {
    /*
     * Builds on what initialise() left: an index that did not load cleanly was replaced by an empty one there, and
     * an incomplete but sound index is completed, as adding a name that is already present changes nothing
     */
    openFile(true);

    if (state != RecordState::Synced) {
        LOG_ERROR("ER0361", "Index %s could not be opened for writing", fileName);
        return;
    }

    // Synced once, when closed
    syncEachWrite(false);
    addAll();
    closeFile();
    syncEachWrite(true);
}

bool Index::keepCopy(const char *fromPath, const char *toPath) {
    const bool same = same_bytes(fromPath, toPath);

    if (same) {
        return true;
    }

    const bool copied = copy_whole_file(fromPath, toPath);

    // A copy cut short does not match its source: rebuilt where it is used, or copied again at the next start
    if (!copied) {
        LOG_ERROR("ER1404", "Index: %s could not be copied to %s", fromPath, toPath);
        return false;
    }

    LOG_STATUS("Index: %s copied to %s", fromPath, toPath);
    return true;
}

void Index::wrapAdd(const lookup_seq &in, uint32_t value) {

    vertex.reset();
    vertex.readAt(0);

    for (int i = 0; i < in.length; i++) {
        if (vertex.getState() != RecordState::Synced) {
            return;
        }

        uint32_t next = childOf(vertex, in.buffer[i]);

        if (next == 0) {
            makeNextVertex(in.buffer[i]);

            if (nextVertex.getState() != RecordState::Synced) {
                return;
            }

            next = nextVertex.getVertexIndex();
        }

        vertex.reset();
        vertex.readAt(next);
    }

    if (vertex.getState() != RecordState::Synced) {
        return;
    }

    // A name already present keeps its value, and is not counted again
    if (vertex.isResult()) {
        return;
    }

    vertex.setValue(value);

    if (vertex.getState() != RecordState::Synced) {
        LOG_ERROR("ER0217", "Could not save the value of a vertex");
        return;
    }

    // Record first, count second: an add cut short leaves the count short, and the index is rebuilt
    header.incrementMatchCount();

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0218", "Could not increment match count");
        return;
    }
}


bool Index::findFirstMatch(uint32_t root, index_result_t *result) {
    readVertex(nextVertex, root);

    if (nextVertex.getState() != RecordState::Synced) {
        LOG_ERROR("ER0208", "Failed to read node %lu", (unsigned long) root);
        return false;
    }

    // A value found already is passed over, the search going on below it, by the first child
    if ((nextVertex.getFlags() & 1) && !already_found(*result, nextVertex.getValue())) {
        result->results[ result->count ] = nextVertex.getValue();
        result->count++;
        return true;
    }

    const uint32_t first = nextVertex.getFirst();
    return first != 0 && findFirstMatch(first, result);
}

bool Index::readVertex(IndexVertex &target, const uint32_t number) {
    target.reset();
    target.readAt(number);

    return target.getState() == RecordState::Synced;
}

void Index::openFile(const bool rw) {
    fileDescriptor = open_file(fileName, rw ? O_RDWR : O_RDONLY);

    if (fileDescriptor < 0) {
        LOG_ERROR("ER0209", "Failed to open existing index file, errno %d", errno);
        state = RecordState::Corrupt;
        return;
    }
    header.setFileDescriptor(fileDescriptor);
    vertex0.setFileDescriptor(fileDescriptor);
    vertex.setFileDescriptor(fileDescriptor);
    nextVertex.setFileDescriptor(fileDescriptor);
    sibling.setFileDescriptor(fileDescriptor);

    header.reset();
    vertex0.reset();
    header.read();
    vertex0.readAt(0);

    state = header.getState() == RecordState::Synced && vertex0.getState() == RecordState::Synced ?
        RecordState::Synced :
        RecordState::Corrupt;
}

void Index::syncEachWrite(const bool sync) {
    header.syncEachSave = sync;
    vertex0.syncEachSave = sync;
    vertex.syncEachSave = sync;
    nextVertex.syncEachSave = sync;
    sibling.syncEachSave = sync;
}

void Index::closeFile() {
    fsync(fileDescriptor);
    close(fileDescriptor);
    fileDescriptor = -1;
}

bool Index::isEmpty() {
    return header.getVertexCount() == 1;
}

uint32_t Index::getVertexCount() {
    return header.getVertexCount();
}

uint32_t Index::getMatchCount() {
    return header.getMatchCount();
}

void Index::autocomplete(file_string *input) {
    lookup_seq lookup = sanitise(*input);

    openFile();
    lookup = wrapAutocomplete(lookup);
    closeFile();

    int i = 0;

    for (; i < lookup.length; i++) {
        input->buffer[i] = getCharForEdge(lookup.buffer[i]);
    }

    input->buffer[i] = 0;

}

lookup_seq Index::wrapAutocomplete(lookup_seq lookup) {
    lookup_seq result;

    readVertex(vertex, 0);

    int lastResult = 0;

    // First go through the lookup sequence, to position correctly, and incidentally discover if there is no match
    for (int i = 0; i < lookup.length; i++) {
        const uint32_t next = childOf(vertex, lookup.buffer[i]);

        // Not all the letters are there: the longest match so far
        if (next == 0) {
            result.length = lastResult;
            return result;
        }

        result.buffer[i] = lookup.buffer[i];
        result.length = i + 1;

        readVertex(vertex, next);

        if (vertex.isResult() || childCount(vertex) > 1) {
            lastResult = i + 1;
        }
    }

    const uint8_t children = childCount(vertex);

    // A decision point, or a name ending here: as it is. Neither, and nothing further: the last good one
    if (children > 1 || vertex.isResult()) {
        return result;
    }

    if (children == 0) {
        result.length = lastResult;
        return result;
    }

    // Along the vertices of one child and no result: a result with a child after it is a decision point (Deneb and
    // Denebola), and the single result at the end of the name the final point, a good return value
    while (childCount(vertex) == 1 && !vertex.isResult() && result.length < FILE_STRING_LENGTH) {
        readVertex(vertex, vertex.getFirst());
        result.buffer[result.length] = vertex.getEdge();
        result.length++;
    }

    // Out of characters with no match falls back on the last known good value
    if (childCount(vertex) == 0 && !vertex.isResult()) {
        result.length = lastResult;
    }

    return result;
}


bool Index::isLegalCharacter(char c) {
    return
            (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            (c == '-') ||
            (c == '/') ||
            (c == '.');
}

uint8_t Index::getIndexEdge(char c) {
    uint8_t result = INDEX_ILLEGAL_CHARACTER;

    result = c >= 'a' && c <= 'z' ? c - 'a' : result;
    result = c >= 'A' && c <= 'Z' ? c - 'A' : result;
    result = c >= '0' && c <= '9' ? c - '0' + 26 : result;
    result = c == '-' ? 36 : result;
    result = c == '/' ? 37 : result;
    result = c == '.' ? 38 : result;

    return result;
}

char Index::getCharForEdge(uint8_t e) {
    char result = ' ';

    result = e < 26 ? 'a' + e : result;
    result = e >= 26 && e < 36 ? '0' + (e - 26) : result;

    result = e == 36 ? '-' : result;
    result = e == 37 ? '/' : result;
    result = e == 38 ? '.' : result;

    return result;
}


// Record bodies

void IndexHeader::setFileType() {
    setByte(0, FILE_TYPE_INDEX);
    save(syncEachSave);
}


void IndexHeader::incrementVertexCount() {
    updateInteger(1, getVertexCount() + 1);
    save(syncEachSave);
}

void IndexHeader::decrementMatchCount() {
    const uint32_t count = getMatchCount();
    updateInteger(5, count > 0 ? count - 1 : 0);
    save(syncEachSave);
}

void IndexHeader::incrementMatchCount() {
    updateInteger(5, getMatchCount() + 1);
    save(syncEachSave);
}


void IndexVertex::setVertexIndex(uint32_t index) {
    if (index >= INDEX_MAX_VERTICES) {
        LOG_ERROR("ER0210", "Index full");
        state = RecordState::Corrupt;
        return;
    }

    setInteger(0, index);
}


void IndexVertex::setValue(uint32_t value) {
    if (isResult()) {
        return;
    }

    setFlags(getFlags() | uint8_t(1));
    updateInteger(10, value);
    save(syncEachSave);
}


void IndexVertex::clearValue() {
    if (!isResult()) {
        return;
    }

    setFlags(getFlags() & (uint8_t) ~1);
    updateInteger(10, 0);
    save(syncEachSave);
}


void IndexVertex::setFirst(const uint32_t child) {
    if (child == 0) {
        LOG_ERROR("ER0213", "Attempting to delete an edge");
        return;
    }

    updateInteger(14, child);
    save(syncEachSave);
}


// For a new vertex, set before it is saved; for one in the file, saved at once, as when a sibling is put in after it
void IndexVertex::setNextSibling(const uint32_t following) {
    if (getState() == RecordState::Synced) {
        updateInteger(18, following);
        save(syncEachSave);
        return;
    }

    setInteger(18, following);
}
