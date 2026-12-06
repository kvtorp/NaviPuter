#include "persistence.h"
#include <geodesy.h>

PersistenceRecord Persistence = PersistenceRecord();

// Kept for the write mark, which save_persistence() brings up to date
static PersistenceHeader persistenceHeader = PersistenceHeader();

// A new record with the defaults, not yet saved. All zero is the rest: no positions, nothing set
static void set_defaults() {
    Persistence.reset();
    Persistence.setYear(0);
    Persistence.setHeightOfEye(0);
    Persistence.setShapeRatioThreshold(DEFAULT_SHAPE_RATIO_THRESHOLD);
    Persistence.setLogDestination(DEFAULT_LOG_DESTINATION);
}

void setup_persistence() {
    PersistenceHeader &header = persistenceHeader;

    LOG_STATUS("Persistence setup");

    // On the card and in the flash, kept open for the device's life: every save goes to both
    const own_file_t file = open_own_file(PERSISTENCE_FILE, FILE_TYPE_PERSISTENCE, true);

    if (file.primary < 0) {
        LOG_ERROR("ER0123", "Failed to open persistence file for RW");
        // Kept in memory only, so that the values can still be used until a restart
        set_defaults();
        return;
    }

    header.setFileDescriptors(file);
    Persistence.setFileDescriptors(file);
    header.read();
    Persistence.readAt(0);

    // A file of another type, such as one from before the write mark, does not hold this record
    const bool headerRight = header.getState() == RecordState::Synced &&
                             header.getFileType() == FILE_TYPE_PERSISTENCE;

    if (!headerRight || Persistence.getState() != RecordState::Synced) {
        header.reset();
        header.setFileType();
        header.setVersion();
        header.saveHeader();

        set_defaults();
        Persistence.saveRecord();
    }

    if (header.getState() != RecordState::Synced) {
        LOG_ERROR("ER0124", "Persistence header not OK");
    }
    if (Persistence.getState() != RecordState::Synced) {
        LOG_ERROR("ER0125", "Persistence record not OK");
    }
}

bool save_persistence() {
    // The write mark, at most once a boot: the header is saved only when it changes
    if (persistenceHeader.markWrite()) {
        persistenceHeader.saveHeader();
    }

    Persistence.saveRecord();

    if (Persistence.getState() != RecordState::Synced) {
        LOG_ERROR("ER0126", "Persistence record could not be saved, the change is lost on restart");
        return false;
    }

    return true;
}


// Record bodies

void PersistenceRecord::setOriginLatLon(const double latitude, const double longitude, const provenance_option provenance) {
    setPlace(ORIGIN, position_at_lat_lon(latitude, longitude), provenance);
}


void PersistenceRecord::setOriginLocation(const Vector3D &location, const provenance_option provenance) {
    setPlace(ORIGIN, position_at_location(location), provenance);
}


void PersistenceRecord::setDestinationLatLon(const double latitude, const double longitude, const provenance_option provenance) {
    setPlace(DESTINATION, position_at_lat_lon(latitude, longitude), provenance);
}


void PersistenceRecord::setDestinationLocation(const Vector3D &location, const provenance_option provenance) {
    setPlace(DESTINATION, position_at_location(location), provenance);
}


void PersistenceRecord::setCourse(const double course, const provenance_option provenance) {
    setScalar(COURSE, normalise_course(course), provenance);
}


position_p PersistenceRecord::getPlace(const size_t offset) const {
    position_p place;
    place.position.longitude = getDouble(offset + PLACE_LONGITUDE);
    place.position.latitude = getDouble(offset + PLACE_LATITUDE);
    place.position.location = getField<Vector3D>(offset + PLACE_LOCATION);
    place.provenance = provenance_option(getByte(offset + PLACE_PROVENANCE));

    return place;
}


void PersistenceRecord::setPlace(const size_t offset, const position_coords &position, const provenance_option provenance) {
    updateDouble(offset + PLACE_LONGITUDE, position.longitude);
    updateDouble(offset + PLACE_LATITUDE, position.latitude);
    updateField<Vector3D>(offset + PLACE_LOCATION, position.location);
    updateByte(offset + PLACE_PROVENANCE, provenance);
}


scalar_p PersistenceRecord::getScalar(const size_t offset) const {
    scalar_p scalar;
    scalar.value = getDouble(offset);
    scalar.provenance = provenance_option(getByte(offset + SCALAR_PROVENANCE));

    return scalar;
}


void PersistenceRecord::setScalar(const size_t offset, const double value, const provenance_option provenance) {
    updateDouble(offset, value);
    updateByte(offset + SCALAR_PROVENANCE, provenance);
}
