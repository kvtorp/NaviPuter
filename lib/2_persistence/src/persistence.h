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
    // 2: origin and destination with their locations; 3: the logging destination; 4: origin and destination out, kept
    // as waypoints (info/waypoints.md); 5: the heading reference (info/magnetic.md); 6: the own variation; 7: the web
    // view's password (info/web-view.md)
    void setVersion() {
        updateShort(1, 7);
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
 * Loxodromic data; the origin and destination are waypoints of their own (places.h, info/waypoints.md)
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
 * Plan view 1 byte, plan_view_t
 * Night mode 1 byte, 1 for night (Screen::setNight)
 * Backlight by day 1 byte, out of 255, 0 for the default (Screen::setBrightness)
 * Backlight at night 1 byte, the same
 * Index correction 8 bytes, radians: added to every sextant reading, the index error turned over
 * Heading reference 1 byte, heading_reference_t: headings shown and typed true or magnetic
 * Own variation (own_variation_t): set 1 byte, 1 for set; variation 8 bytes, degrees; the rose's year 8 bytes;
 * annual change 8 bytes, degrees; latitude 8 bytes, longitude 8 bytes, degrees; radius 8 bytes, nm
 * Home password scrambled 1 byte: 1 when the home password is scrambled for this device, 0 when plain, as before
 * Unused 15 bytes: once the web view's password, made on the device; now one for all (WEB_PASSWORD, 2026-12-27)
 * Home network 32 bytes, text: the name of the WiFi the web view joins first (info/web-view.md); empty for none
 * Home password 64 bytes: its password, 63 characters at most, empty for an open network; scrambled, the room after it
 * too, by a key of the chip's own, its eFuse unique id and its MAC (the user, 2026-12-27)
 *
 * Checksum 2 bytes
 *
 * A file of an older, shorter record does not read, and is replaced by a new one with the defaults
 */

// Starting point only, to be calibrated: a normal cluster gives 1.41 (circular) to 1.71 (along a line)
constexpr double DEFAULT_SHAPE_RATIO_THRESHOLD = 2.0;

class PersistenceRecord : public LineRecord<244, PersistenceHeader::bufferLength> {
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
     * save_persistence() after a change. The origin and destination are not here: they are waypoints (places.h)
     */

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
        return getDouble(43);
    }
    void setOdometer(double odo) {
        updateDouble(43, odo);
    }

    // Settings

    double getHeightOfEye() const {
        return getDouble(51);
    }
    void setHeightOfEye(double meters) {
        updateDouble(51, meters);
    }

    double getShapeRatioThreshold() const {
        return getDouble(59);
    }
    void setShapeRatioThreshold(double ratio) {
        updateDouble(59, ratio);
    }

    // A value out of range, read from the file, is the default
    log_destination_t getLogDestination() const {
        const uint8_t destination = getByte(67);
        return destination < LOG_DESTINATIONS ? (log_destination_t) destination : DEFAULT_LOG_DESTINATION;
    }
    void setLogDestination(const log_destination_t destination) {
        updateByte(67, destination);
    }

    // How Plan > Execute shows the plan; a value out of range is the list
    plan_view_t getPlanView() const {
        const uint8_t view = getByte(68);
        return view < PLAN_VIEWS ? (plan_view_t) view : PLAN_VIEW_LIST;
    }
    void setPlanView(const plan_view_t view) {
        updateByte(68, view);
    }

    // The screen in red for dark-adapted eyes; anything but 1 is day
    bool getNight() const {
        return getByte(69) == 1;
    }
    void setNight(const bool night) {
        updateByte(69, night ? 1 : 0);
    }

    // The backlight by day and at night, out of 255; 0 for the default
    uint8_t getDayBrightness() const {
        return getByte(70);
    }
    void setDayBrightness(const uint8_t level) {
        updateByte(70, level);
    }

    uint8_t getNightBrightness() const {
        return getByte(71);
    }
    void setNightBrightness(const uint8_t level) {
        updateByte(71, level);
    }

    // Radians, added to each sextant reading: the reading on the horizon turned over (Settings > Index error)
    double getIndexCorrection() const {
        return getDouble(72);
    }
    void setIndexCorrection(const double radians) {
        updateDouble(72, radians);
    }

    // How headings are shown and typed; a value out of range is true
    heading_reference_t getHeadingReference() const {
        const uint8_t reference = getByte(80);
        return reference < HEADING_REFERENCES ? (heading_reference_t) reference : HEADING_TRUE;
    }
    void setHeadingReference(const heading_reference_t reference) {
        updateByte(80, reference);
    }

    // The navigator's own variation, or automatic: the model's (Settings > Variation)
    own_variation_t getOwnVariation() const;
    void setOwnVariation(const own_variation_t &own);
    void clearOwnVariation() {
        setOwnVariation(own_variation_t());
    }

    /*
     * The home network the web view joins first, before it starts its own access point (the user, 2026-12-27): its
     * name and password into the given room, WEB_HOME_NAME_LENGTH + 1 and WEB_HOME_PASSWORD_LENGTH + 1 characters at
     * least. An empty name for none
     */
    void getHomeNetwork(char *name, size_t nameSize, char *password, size_t passwordSize) const;
    void setHomeNetwork(const char *name, const char *password);

    /*
     * At startup: a password kept plain, from before the scrambling, scrambled; one of a card borrowed from another
     * device, which this one cannot unscramble, cleared, the name kept. True if changed, to be saved
     */
    bool adoptHomeNetwork(bool borrowed);

    // For the self test: the home password's bytes as the card keeps them
    void getHomePasswordAsKept(uint8_t *kept, size_t size) const;


protected:

    uint32_t getIndex() const override { return 0; }

private:

    // Offsets of the scalars with a provenance, each a value and its provenance
    static constexpr size_t COURSE = 7;
    static constexpr size_t DISTANCE = 16;
    static constexpr size_t SPEED = 25;
    static constexpr size_t DURATION = 34;
    static constexpr size_t SCALAR_PROVENANCE = 8;

    scalar_p getScalar(const size_t offset) const;

    void setScalar(const size_t offset, const double value, const provenance_option provenance);
};

void setup_persistence();

// Saves the record after its setters have changed it. False if it could not be saved: the change then holds until a
// restart
bool save_persistence();

extern PersistenceRecord Persistence;






#endif //NAVIPUTER_PERSISTENCE_H
