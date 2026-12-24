//
// The autocomplete index: a tree on file of the names, looked up as they are typed, see info/autocomplete-tree.md
//

#ifndef NAVIPUTER_INDEX_H
#define NAVIPUTER_INDEX_H

#include <records.h>

constexpr uint8_t INDEX_ILLEGAL_CHARACTER = 255;
constexpr uint32_t INDEX_MAX_VERTICES = 25000000;
constexpr uint8_t INDEX_MAX_EDGES = 39;

typedef struct lookup_seq {
    int length = 0;
    uint8_t buffer[FILE_STRING_LENGTH] = {};
} lookup_seq;

typedef struct index_result_t {
    int count = 0;
    uint32_t results[6] = {};
} index_result_t;




class IndexHeader : public HeaderRecord<11> {
public:
    // Whether every save is synced; false while the index is built, synced once when its file is closed
    bool syncEachSave = true;

    uint8_t getFileType() const {
        return getByte(0);
    }

    void setFileType();

    uint32_t getVertexCount() const {
        return getInteger(1);
    }

    void setVertexCount(uint32_t vertices) {
        updateInteger(1, vertices);
    }

    void incrementVertexCount();

    // The number of names in the index: the vertices that hold a result. Compared with the number of entries in the
    // index's source, it tells whether the index is complete
    uint32_t getMatchCount() const {
        return getInteger(5);
    }

    void incrementMatchCount();

    void decrementMatchCount();

};

// The layout is NaviFication's (formats/index.toml), compact since 2026-12-24: a vertex names its first child and its
// next sibling, the siblings in the order of their characters; the classes here add the index's behaviour
static_assert(INDEX_HEADER_SIZE == 11 && INDEX_RECORD_SIZE == 24 && INDEX_EDGES == 39,
              "The index's layout is NaviFication's: the offsets below follow it");

class IndexVertex : public LineRecord<INDEX_RECORD_SIZE, IndexHeader::bufferLength> {
public:
    // As the header's
    bool syncEachSave = true;

    void saveVertex() {
        save(syncEachSave);
    }

    uint32_t getVertexIndex() const {
        return getInteger(0);
    }
    void setVertexIndex(uint32_t index);

    uint32_t getParent() const {
        return getInteger(4);
    }
    void setParent(uint32_t parent) {
        updateInteger(4, parent);
    }

    // The character from the parent to here, as its edge
    uint8_t getEdge() const {
        return getByte(8);
    }
    void setEdge(uint8_t edge) {
        updateByte(8, edge);
    }

    uint8_t getFlags() const {
        return getByte(9);
    }
    void setFlags(uint8_t flags) {
        updateByte(9, flags);
    }
    bool isResult() const {
        return ( getFlags() & 1 ) > 0;
    }

    uint32_t getValue() const {
        return getInteger(10);
    }
    void setValue(uint32_t value);

    // No longer a result: the name stays in the tree, but finds nothing
    void clearValue();

    // The first child, of the lowest character, and the next sibling, of a higher one; 0 for none
    uint32_t getFirst() const {
        return getInteger(14);
    }
    void setFirst(uint32_t vertex);

    uint32_t getNextSibling() const {
        return getInteger(18);
    }
    void setNextSibling(uint32_t vertex);

protected:
    uint32_t getIndex() const override {
        return getVertexIndex();
    }
};



class Index {
public:

    Index(const char * fn);

    virtual ~Index() = default;

    virtual void initialise();

    lookup_seq sanitise(file_string input);

    index_result_t lookup(file_string lookup);
    index_result_t lookup(lookup_seq lookup);

    bool exists(file_string lookup);
    bool exists(lookup_seq lookup);

    void add(file_string input, uint32_t value);
    void add(lookup_seq input, uint32_t value);

    /*
     * A name no longer a result, its vertices kept (autocomplete-tree.md): the count of names lowered. As add(), with
     * the file open for writing
     */
    void remove(file_string input);
    void remove(lookup_seq input);

    /*
     * Builds the index afresh from its source, addAll() adding every name: in memory (ram_files.h), then written out in
     * a row where it belongs; where memory runs short, in its file, as an index of many names may not fit. True if
     * built in memory. Read afresh afterwards
     */
    bool rebuild();

    // The index at fromPath copied whole to toPath, unless toPath holds the same: the flash's copy of an index on the
    // card. True if toPath holds the same afterwards
    static bool keepCopy(const char *fromPath, const char *toPath);

    void autocomplete(file_string *input);

    static bool isLegalCharacter(char c);
    static uint8_t getIndexEdge(char c);
    static char getCharForEdge(uint8_t);

    // Virtual, as is reading a vertex: an index read through the copies of a data file opens and reads them its own way
    virtual void openFile(bool rw = false);
    virtual void closeFile();

    /*
     * Whether every write is synced as it is made. Off while an index is built in a row: a sync of every small write
     * costs minutes on the flash, and an index cut short is found at the next start (its count of names) and built
     * again, as it is distilled from the catalogues. closeFile() syncs it
     */
    void syncEachWrite(bool sync);
    bool isEmpty();
    uint32_t getVertexCount();
    uint32_t getMatchCount();

    RecordState getState() const;

protected:
    // Another file for the index, before initialise(): where it lives may be decided only at startup
    void setFileName(const char *name) {
        fileName = name;
    }

    const char *getFileName() const {
        return fileName;
    }

    // Replaces the file with a new, empty index: header and root vertex; leaves the file open
    void startEmpty();

    // Adds every name of the index's source, the file open for writing; false if a source could not be read whole
    virtual bool addAll() {
        return true;
    }

    // The vertex of a number read into target, from the file open: true if sound. Looking up reads through this
    virtual bool readVertex(IndexVertex &target, uint32_t number);

private:

    const char *fileName = nullptr;
    int fileDescriptor = -1;
    RecordState state = RecordState::New;
    IndexHeader header = IndexHeader();
    IndexVertex vertex0 = IndexVertex();
    IndexVertex vertex = IndexVertex();
    IndexVertex nextVertex = IndexVertex();
    IndexVertex sibling = IndexVertex();

    char memoryPath[DATA_PATH_LENGTH] = {};     // While built in memory: /ram/ and the file's name

    bool rebuildInMemory();
    void rebuildInPlace();
    void wrapRemove(const lookup_seq &input);
    void makeNextVertex(uint8_t edge);
    bool findFirstMatch(uint32_t root, index_result_t *result);

    // The child of parent led to by edge, along its siblings, read into sibling; 0 if it has none
    uint32_t childOf(const IndexVertex &parent, uint8_t edge);

    // The children of a vertex: 0, 1, or 2 for two or more, the first read into sibling
    uint8_t childCount(const IndexVertex &parent);

    index_result_t wrapLookup(lookup_seq lookup);
    bool wrapExists(lookup_seq lookup);
    void wrapAdd(const lookup_seq &input, uint32_t value);
    lookup_seq wrapAutocomplete(lookup_seq lookup);

};

#endif //NAVIPUTER_INDEX_H
