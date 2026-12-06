//
// The persistence record: the state of the device kept on the card, the navigation values and settings
//

#ifndef NAVIPUTER_PERSISTENCE_H
#define NAVIPUTER_PERSISTENCE_H
#include <Arduino.h>
#include <basic_types.h>
#include <logging.h>
#include <records.h>
#include "persistence_types.h"

static const char *PERSISTENCE_FILE PROGMEM = "/sd/navi/persist.bin";

/***
 * Header:
 * File type 1 byte
 * Version 2 bytes
 * Write mark 10 bytes: device 6, boot 4 (MarkedHeader, records.h)
 * Checksum 2 bytes
 */

class PersistenceHeader : public MarkedHeader<15> {
public:

    uint8_t getFileType() const {
        return getByte(0);
    }
    void setFileType() {
        updateByte(0, FILE_TYPE_PERSISTENCE);
    }

    uint16_t getVersion() const {
        return getShort(1);
    }
    // 2: origin and destination with their locations; 3: the logging destination
    void setVersion() {
        updateShort(1, 3);
    }

    // Every header saved carries the write mark of this boot
    void saveHeader() {
        markWrite();
        save();
    }
};

/***
 * Record (singular):
 * Time
 * Hour 1 byte
 * Minute 1 byte
 * Second 1 byte
 * Date
 * Year 2 bytes
 * Month 1 byte
 * Day 1 byte
 *
 * Loxodromic data
 * Origin
 * Longitude 8 bytes
 * Latitude 8 bytes
 * Location x, y, z 8 bytes each, earth-fixed geocentric
 * Provenance 1 byte
 * Destination
 * Longitude 8 bytes
 * Latitude 8 bytes
 * Location x, y, z 8 bytes each, earth-fixed geocentric
 * Provenance 1 byte
 * Course 8 bytes
 * Provenance 1 byte
 * Distance 8 bytes
 * Provenance 1 byte
 * Speed 8 bytes
 * Provenance 1 byte
 * Duration 8 bytes
 * Provenance 1 byte
 * Odometer 8 bytes
 *
 * Settings
 * Height of eye 8 bytes, meters
 * Shape ratio threshold 8 bytes, CEP75 / CEP50 above which a fix has a heavy tail
 * Logging destination 1 byte, log_destination_t
 *
 * Checksum 2 bytes
 *
 * A file of an older, shorter record does not read, and is replaced by a new one with the defaults
 */

// Starting point only, to be calibrated: a normal cluster gives 1.41 (circular) to 1.71 (along a line)
constexpr double DEFAULT_SHAPE_RATIO_THRESHOLD = 2.0;

class PersistenceRecord : public LineRecord<152, PersistenceHeader::bufferLength> {
public:

    void saveRecord() {
        save();

    }

    uint8_t getHour() const {
        return getByte(0);
    }
    void setHour(uint8_t hour) {
        updateByte(0, hour);
    }

    uint8_t getMinute() const {
        return getByte(1);
    }
    void setMinute(uint8_t minute) {
        updateByte(1, minute);
    }

    uint8_t getSecond() const {
        return getByte(2);
    }
    void setSecond(uint8_t second) {
        updateByte(2, second);
    }

    uint16_t getYear() const {
        return getShort(3);
    }
    void setYear(uint16_t year) {
        updateShort(3, year);
    }

    uint8_t getMonth() const {
        return getByte(5);
    }
    void setMonth(uint8_t month) {
        updateByte(5, month);
    }

    uint8_t getDay() const {
        return getByte(6);
    }
    void setDay(uint8_t day) {
        updateByte(6, day);
    }

    /*
     * Loxodromic data
     * The record is where these are kept: they are read from it when needed, and the record is saved with
     * save_persistence() after a change. A position is kept both ways, latitude and longitude and the location, and
     * reads back exactly as it was set: a setter takes one way and computes the other.
     */

    position_p getOrigin() const {
        return getPlace(ORIGIN);
    }
    void setOriginLatLon(const double latitude, const double longitude, const provenance_option provenance);
    void setOriginLocation(const Vector3D &location, const provenance_option provenance);
    // A copy of another place, both ways as they are
    void setOrigin(const position_p &place) {
        setPlace(ORIGIN, place.position, place.provenance);
    }
    void clearOrigin() {
        setPlace(ORIGIN, position_coords{}, NOT_SET);
    }

    position_p getDestination() const {
        return getPlace(DESTINATION);
    }
    void setDestinationLatLon(const double latitude, const double longitude, const provenance_option provenance);
    void setDestinationLocation(const Vector3D &location, const provenance_option provenance);
    void clearDestination() {
        setPlace(DESTINATION, position_coords{}, NOT_SET);
    }

    // Degrees, kept in [0, 360)
    scalar_p getCourse() const {
        return getScalar(COURSE);
    }
    void setCourse(const double course, const provenance_option provenance);
    void clearCourse() {
        setScalar(COURSE, 0, NOT_SET);
    }

    // nm
    scalar_p getDistance() const {
        return getScalar(DISTANCE);
    }
    void setDistance(const double distance, const provenance_option provenance) {
        setScalar(DISTANCE, distance, provenance);
    }
    void clearDistance() {
        setScalar(DISTANCE, 0, NOT_SET);
    }

    // Knots
    scalar_p getSpeed() const {
        return getScalar(SPEED);
    }
    void setSpeed(const double speed, const provenance_option provenance) {
        setScalar(SPEED, speed, provenance);
    }
    void clearSpeed() {
        setScalar(SPEED, 0, NOT_SET);
    }

    // Hours
    scalar_p getDuration() const {
        return getScalar(DURATION);
    }
    void setDuration(const double duration, const provenance_option provenance) {
        setScalar(DURATION, duration, provenance);
    }
    void clearDuration() {
        setScalar(DURATION, 0, NOT_SET);
    }

    double getOdometer() const {
        return getDouble(125);
    }
    void setOdometer(double odo) {
        updateDouble(125, odo);
    }

    // Settings

    double getHeightOfEye() const {
        return getDouble(133);
    }
    void setHeightOfEye(double meters) {
        updateDouble(133, meters);
    }

    double getShapeRatioThreshold() const {
        return getDouble(141);
    }
    void setShapeRatioThreshold(double ratio) {
        updateDouble(141, ratio);
    }

    // A value out of range, read from the file, is the default
    log_destination_t getLogDestination() const {
        const uint8_t destination = getByte(149);
        return destination < LOG_DESTINATIONS ? (log_destination_t) destination : DEFAULT_LOG_DESTINATION;
    }
    void setLogDestination(const log_destination_t destination) {
        updateByte(149, destination);
    }


protected:

    uint32_t getIndex() const override { return 0; }

private:

    // Offsets of the origin and destination, and of the fields within each: longitude, latitude, location, provenance
    static constexpr size_t ORIGIN = 7;
    static constexpr size_t DESTINATION = 48;
    static constexpr size_t PLACE_LONGITUDE = 0;
    static constexpr size_t PLACE_LATITUDE = 8;
    static constexpr size_t PLACE_LOCATION = 16;
    static constexpr size_t PLACE_PROVENANCE = 40;

    // Offsets of the scalars with a provenance, each a value and its provenance
    static constexpr size_t COURSE = 89;
    static constexpr size_t DISTANCE = 98;
    static constexpr size_t SPEED = 107;
    static constexpr size_t DURATION = 116;
    static constexpr size_t SCALAR_PROVENANCE = 8;

    position_p getPlace(const size_t offset) const;

    void setPlace(const size_t offset, const position_coords &position, const provenance_option provenance);

    scalar_p getScalar(const size_t offset) const;

    void setScalar(const size_t offset, const double value, const provenance_option provenance);
};

void setup_persistence();

// Saves the record after its setters have changed it. False if it could not be saved: the change then holds until a
// restart
bool save_persistence();

extern PersistenceRecord Persistence;






#endif //NAVIPUTER_PERSISTENCE_H
