//
// The collections (info/lights.md, NaviFication decisions/collections.toml): background information the pipeline
// makes, the world's lights, on the card alone in every copy of the card's set. A collection is its places, in the
// waypoints' layout, the index of their names, in the autocomplete index's, and the index of their location hashes
// in the same layout, with the lists of places it leads to; all read from the first copy that
// holds a record sound, and a damaged copy marked, as the data files are (DataFile). A place is never one of the
// navigator's own: it is read, and copied where it is used. Without the card the collection is simply not there.
//

#ifndef NAVIPUTER_COLLECTIONS_H
#define NAVIPUTER_COLLECTIONS_H
#include <data_files.h>
#include <file_formats.h>
#include <index.h>
#include <waypoints.h>
#include <nearby.h>

typedef BackgroundWaypointsHeaderLayout CollectionHeader;
typedef BackgroundWaypointsRecordLayout CollectionRecord;
typedef BackgroundIndexHeaderLayout CollectionIndexHeader;
typedef BackgroundIndexRecordLayout CollectionIndexRecord;
typedef BackgroundLocationIndexHeaderLayout LocationIndexHeader;
typedef BackgroundLocationIndexRecordLayout LocationIndexRecord;
typedef BackgroundLocationListsHeaderLayout LocationListsHeader;
typedef BackgroundLocationListsRecordLayout LocationListsRecord;


/*
 * The index of a collection's names, read through its copies: looked up and autocompleted, never written, and never
 * rebuilt here (info/lights.md, the user 2026-12-17): NaviMeris keys the names by NaviFication's word lists, which the
 * device does not have. A damaged copy is repaired from the others (Collection::repairIndex); initialise() and
 * rebuild() of an Index are not used for it
 */
class CollectionIndex : public Index {
public:
    explicit CollectionIndex(const char *name);

    void initialise() override { }
    void openFile(bool rw = false) override;
    void closeFile() override;

    // The names it holds, by its header: a name and a WP<number> for each place; 0 if no copy can be read
    uint32_t names();

    DataFile<CollectionIndexHeader> file;

protected:
    bool readVertex(IndexVertex &target, uint32_t number) override;
};

class Collection {
public:
    // label: what the navigator calls it, "Lights"; the files: their names in each copy folder, the index's nullptr for
    // a collection without one, seen near alone
    Collection(const char *label, const char *file, const char *index, const char *locationIndexFile,
               const char *locationListsFile);

    const char *label() const {
        return name;
    }

    // Whether a copy of its places can be read: on the card, and sound enough to open
    bool present();

    // Whether it has a name index, and is looked up by name (Charted); else it is seen near alone, in Nearby
    bool hasIndex() const {
        return named;
    }

    // The places it holds; 0 when it is not there
    uint32_t count();

    /*
     * The place in a slot, from the first copy holding it sound; false if none does, or it is beyond the file. The copy
     * is closed after, unless kept open for the next, as a reading of them all does, which takes 5 ms a place when it
     * opens the copy each time (Nearby, 2026-12-18): close() or lights_done() after
     */
    bool get(uint32_t slot, waypoint_t *waypoint, bool keepOpen = false);

    // The slots of the places whose names or numbers begin with what is typed, at most six; none without an index
    index_result_t lookup(const lookup_seq &typed);

    // What is typed taken on to where the names part (Index::autocomplete)
    void autocomplete(file_string *typed);

    lookup_seq sanitise(const file_string &typed) {
        return index.sanitise(typed);
    }

    /*
     * The location index (the user, 2026-12-18, info/lights.md): the position's hash followed down its tree as far as
     * it goes, the cell of each length on the way with its run in the lists; a cell shorter than listedFrom is on the
     * way, without a run. False when no copy of the index can be read; then the places are read one by one, as before it
     */
    bool locationPath(const file_string &hash, uint8_t listedFrom, location_path_t *path);

    /*
     * One place of a run in the location lists: its slot, and whether it is the run's last. The copy is kept open for
     * the next, as a run is read through: close() after
     */
    bool runEntry(uint32_t entry, uint32_t *slot, bool *last);

    // For the file check's repair: a copy of the places, of an index or of the lists, rebuilt from the others
    // (DataFile::repair)
    bool repairPlaces(uint8_t copy);
    bool repairIndex(uint8_t copy);
    bool repairLocationIndex(uint8_t copy);
    bool repairLocationLists(uint8_t copy);
    bool repairPlacesHeaderCopies(uint8_t copy);
    bool repairIndexHeaderCopies(uint8_t copy);
    bool repairLocationIndexHeaderCopies(uint8_t copy);
    bool repairLocationListsHeaderCopies(uint8_t copy);

    // Every copy closed: the card may go, or the copies in use change
    void close();

private:
    const char *name;
    DataFile<CollectionHeader> places;
    const bool named;
    CollectionIndex index;
    DataFile<LocationIndexHeader> locationIndex;
    DataFile<LocationListsHeader> locationLists;
};

/*
 * The collection of number, of COLLECTIONS (file_formats_types.h): made on the heap when first used, and given back by
 * collections_done(). Their buffers take some 1 KB each, which the indexes built in memory need while nothing reads
 * the collections (ram_files.h); what the data files know of the copies' health is kept apart (file_copy_health), so
 * nothing is lost by it
 */
Collection &collection(uint8_t number);
void collections_done();

/*
 * What a place of the collection of number is marked by in a list of places of every kind (UTF-8): the icon of the
 * first words of its description, as a cardinal mark's topmarks (DESCRIPTION_ICONS), else the collection's mark
 */
const char *place_mark(uint8_t number, const char *description);

// The lights of the world, COLLECTION_LIGHTS; lights_done() gives back every collection
Collection &lights();
void lights_done();

#endif //NAVIPUTER_COLLECTIONS_H
