//
// Created by kvtor on 24/09/2026.
//

#ifndef NAVIPUTER_INDEX_H
#define NAVIPUTER_INDEX_H

#include <persistence.h>
/*
typedef struct index_header_t {
    uint8_t file_type = 100;
    uint32_t total_vertices = 0;
    uint32_t deleted_vertices = 0;

} index_header_t;

typedef struct index_record_t {
    uint32_t index = 0;
    uint32_t parent = 0;
    uint8_t flags = 0;
    uint32_t value = 0;
    uint32_t edges[INDEX_MAX_EDGES] = {};
} index_record_t;
*/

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




class IndexHeader : public HeaderRecord<7> {
public:

    uint8_t getFileType() {
        return getByte(0);
    }

    void setFileType() {
        setByte(0, FILE_TYPE_INDEX);
        save();
    }

    uint32_t getVertexCount() {
        return getInteger(1);
    }

    void setVertexCount(uint32_t vertices) {
        updateInteger(1, vertices);
    }

    void incrementVertexCount() {
        updateInteger(1, getVertexCount() + 1);
        save();
    }

};

class IndexVertex : public LineRecord<171, IndexHeader::bufferLength> {
public:
    void saveVertex() {
        save();
    }

    uint32_t getVertexIndex() {
        return getInteger(0);
    }
    void setVertexIndex(uint32_t index) {
        if (index >= INDEX_MAX_VERTICES) {
            LOG_ERROR("ER0210", "Index full");
            state = RecordState::Corrupt;
            return;
        }

        setInteger(0, index);
    }

    uint32_t getParent() {
        return getInteger(4);
    }
    void setParent(uint32_t parent) {
        updateInteger(4, parent);
    }

    uint8_t getFlags() {
        return getByte(8);
    }
    void setFlags(uint8_t flags) {
        updateByte(8, flags);
    }
    bool isResult() {
        return ( getFlags() & 1 ) > 0;
    }

    uint32_t getValue() {
        return getInteger(9);
    }
    void setValue(uint32_t value) {
        if (isResult()) {
            return;
        }

        setFlags(getFlags() | uint8_t(1));
        updateInteger(9, value);
        save();
    }

    uint8_t getEdgeCount() {
        uint8_t result = 0;

        for (int i = 0; i < INDEX_MAX_EDGES; i++) {
            result += getNext(i) > 0 ? 1 : 0;
        }

        return result;
    }

    uint32_t getNext(uint8_t edge) {
        if (edge >= INDEX_MAX_EDGES) {
            LOG_ERROR("ER0211", "Reading edge out of bounds");
            return 0;
        }
        return getInteger(13 + 4 * edge);
    }
    void setNext(uint8_t edge, uint32_t vertex) {
        if (edge >= INDEX_MAX_EDGES) {
            LOG_ERROR("ER0212", "Setting edge out of bounds");
            return;
        }

        if (vertex == 0) {
            LOG_ERROR("ER0213", "Attempting to delete an edge");
            return;
        }

        if (getNext(edge) > 0) {
            if (vertex == getNext(edge))
                return;
            LOG_ERROR("ER0214", "Attempting to update an edge");
            return;
        }

        updateInteger(13 + 4 * edge, vertex);
        save();
    }

protected:
    uint32_t getIndex() override {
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
    bool isEmpty();
    uint32_t getVertexCount();

    RecordState getState() const;

private:

    const char *fileName = nullptr;
    int fileDescriptor = -1;
    RecordState state = RecordState::New;
    IndexHeader header = IndexHeader();
    IndexVertex vertex0 = IndexVertex();
    IndexVertex vertex = IndexVertex();
    IndexVertex nextVertex = IndexVertex();

    // Replaces the file with a new, empty index: header and root vertex; leaves the file open
    void startEmpty();
    void makeNextVertex(uint8_t edge);
    bool findFirstMatch(uint32_t root, index_result_t *result);

    index_result_t wrapLookup(lookup_seq lookup);
    bool wrapExists(lookup_seq lookup);
    void wrapAdd(const lookup_seq &input, uint32_t value);
    lookup_seq wrapAutocomplete(lookup_seq lookup);

};

#endif //NAVIPUTER_INDEX_H
