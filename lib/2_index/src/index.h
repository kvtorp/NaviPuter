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

};

class IndexVertex : public LineRecord<171, IndexHeader::bufferLength> {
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

    uint8_t getFlags() const {
        return getByte(8);
    }
    void setFlags(uint8_t flags) {
        updateByte(8, flags);
    }
    bool isResult() const {
        return ( getFlags() & 1 ) > 0;
    }

    uint32_t getValue() const {
        return getInteger(9);
    }
    void setValue(uint32_t value);

    uint8_t getEdgeCount() const;

    uint32_t getNext(uint8_t edge) const;
    void setNext(uint8_t edge, uint32_t vertex);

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

    void autocomplete(file_string *input);

    static bool isLegalCharacter(char c);
    static uint8_t getIndexEdge(char c);
    static char getCharForEdge(uint8_t);

    void openFile(bool rw = false);
    void closeFile();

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

private:

    const char *fileName = nullptr;
    int fileDescriptor = -1;
    RecordState state = RecordState::New;
    IndexHeader header = IndexHeader();
    IndexVertex vertex0 = IndexVertex();
    IndexVertex vertex = IndexVertex();
    IndexVertex nextVertex = IndexVertex();

    void makeNextVertex(uint8_t edge);
    bool findFirstMatch(uint32_t root, index_result_t *result);

    index_result_t wrapLookup(lookup_seq lookup);
    bool wrapExists(lookup_seq lookup);
    void wrapAdd(const lookup_seq &input, uint32_t value);
    lookup_seq wrapAutocomplete(lookup_seq lookup);

};

#endif //NAVIPUTER_INDEX_H
