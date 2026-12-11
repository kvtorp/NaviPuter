#include "stars_test.h"
#include "eclipse_calendar.h"
#include "stars_calc.h"
#include <self_test.h>
#include <records.h>
#include <logging.h>
#include <fcntl.h>
#include <unistd.h>

/*
 * The calendar of the eclipses of Jupiter's moons: found by date, against times the Institut de mécanique céleste
 * (IMCCE, Paris) publishes from its own theory of the moons' orbits; and its copies, the flash set's given a span of
 * its own and repaired from the card's.
 */

/*
 * ftp.imcce.fr/pub/ephem/satel/phenjupiter/phenE.2026, in TT to 0.1 minute, of the moment the moon is cut in half; the
 * calendar's, when 5% of its light is left, is later going out and earlier coming back, by up to some minutes
 */
typedef struct published_eclipse_t {
    uint8_t month;          // Of 2026
    uint8_t day;
    uint8_t hour;
    double minute;
    uint8_t moon;
    bool reappears;
} published_eclipse_t;

static const published_eclipse_t PUBLISHED[] = {
    { 3, 1, 3, 49.5, 1, true },
    { 3, 1, 19, 53.7, 3, false },
    { 3, 1, 23, 17.3, 3, true },
    { 3, 2, 22, 18.3, 1, true },
    { 3, 4, 9, 12.4, 2, true },
    { 3, 7, 22, 31.4, 2, true },
    { 3, 8, 23, 53.0, 3, false },
    { 3, 9, 3, 17.3, 3, true },
    { 3, 9, 20, 22.8, 4, false },
    { 3, 10, 0, 38.4, 4, true },
    { 3, 26, 14, 26.0, 4, false },
    { 3, 26, 18, 46.7, 4, true },
    { 11, 2, 1, 44.6, 1, false },
    { 11, 3, 20, 13.1, 1, false },
    { 11, 4, 12, 17.0, 2, false },
    { 11, 8, 1, 33.7, 2, false },
};

static constexpr double TT_MINUS_UTC = 69.184;      // Seconds
static constexpr double MOST_APART = 12;            // Minutes: Callisto fades the slowest
static constexpr double SHORTLY_BEFORE = 30.0 / 1440;

static double julian_date(const uint32_t year, const uint32_t month, const uint32_t day, const double hours) {
    return julian_day_number(year, month, day) - 0.5 + hours / 24;
}

// The calendar's eclipse of the moon published, the first from shortly before; false if none is near
static bool find_published(const published_eclipse_t &published, double *minutesLater) {
    const double date = julian_date(2026, published.month, published.day, published.hour + published.minute / 60) -
                        TT_MINUS_UTC / 86400;
    eclipse_t found;
    double from = date - SHORTLY_BEFORE;

    while (eclipseCalendar.next(from, &found) && found.julianDate < date + SHORTLY_BEFORE) {
        if (found.moon == published.moon && found.reappears == published.reappears) {
            *minutesLater = (found.julianDate - date) * 1440;
            return true;
        }

        from = found.julianDate + 1e-6;
    }

    return false;
}

static void test_calendar(self_test_t *test) {
    char name[96];

    for (const published_eclipse_t &published : PUBLISHED) {
        double later = 0;
        const bool found = find_published(published, &later);

        snprintf(name, sizeof(name), "eclipse of %s, 2026-%02u-%02u %02u:%04.1f TT: %s", jupiter_moon_name(published.moon),
                 (unsigned) published.month, (unsigned) published.day, (unsigned) published.hour, published.minute,
                 published.reappears ? "back, sooner than half of it" : "out, later than half of it");
        const double behind = published.reappears ? -later : later;
        check_true(test, name, found && behind > 0 && behind < MOST_APART);
    }

    // One eclipse in all its parts, and the ones beside it
    eclipse_t eclipse;
    const double night = julian_date(2026, 12, 17, 0);
    const bool next = eclipseCalendar.next(night, &eclipse);
    check_true(test, "the next eclipse from 17 December 2026: Europa goes out at 03:36:04",
               next && eclipse.moon == 2 && !eclipse.reappears && eclipse.time.year == 2026 &&
               eclipse.time.month == 12 && eclipse.time.day == 17 && eclipse.time.hour == 3 &&
               eclipse.time.minute == 36 && eclipse.time.second == 4);
    check_true(test, "its maps: two close in east, Europa close in west and one far west",
               next && eclipse.before == 0x39 && eclipse.after == 0x31);

    eclipse_t other;
    check_true(test, "itself is the next from its own moment",
               next && eclipseCalendar.next(eclipse.julianDate, &other) && other.julianDate == eclipse.julianDate);
    check_true(test, "the one before it: Io the day before",
               next && eclipseCalendar.previous(eclipse.julianDate, &other) && other.moon == 1 && other.time.day == 16);
    check_true(test, "the one after it: Io the day after",
               next && eclipseCalendar.next(eclipse.julianDate + 1e-6, &other) && other.moon == 1 &&
               other.time.day == 18);
    check_true(test, "none known in 2300", !eclipseCalendar.next(julian_date(2300, 1, 1, 0), &other) &&
                                           !eclipseCalendar.previous(julian_date(2300, 1, 1, 0), &other));
}

// In order and possible, with one session, from a date to another; the count
static uint32_t count_in_order(const double from, const double to, bool *inOrder) {
    uint32_t count = 0;
    eclipse_t eclipse;
    double previous = from;
    *inOrder = true;
    eclipseCalendar.begin();

    while (eclipseCalendar.next(previous, &eclipse) && eclipse.julianDate < to) {
        const uint8_t changed = eclipse.before ^ eclipse.after;
        *inOrder = *inOrder && eclipse.julianDate >= previous && changed != 0 && (changed & (changed - 1)) == 0;
        previous = eclipse.julianDate + 1e-6;
        count++;
    }

    eclipseCalendar.end();

    return count;
}

void test_eclipses(self_test_t *test) {
    test_calendar(test);

    bool inOrder = false;
    const uint32_t count = count_in_order(julian_date(2026, 10, 1, 0), julian_date(2027, 1, 1, 0), &inOrder);
    check_true(test, "the last quarter of 2026: every eclipse after the one before, its maps differing in one moon",
               inOrder);
    check_at_least(test, "the last quarter of 2026, eclipses", count, 60, "");
}


// ************** The copies. Called with the self test's data copies in use, every one whole

// The flash set's span in the test: days from the start of the card's
static constexpr uint32_t ECLIPSE_FIRST_DAY = 40;
static constexpr uint16_t ECLIPSE_DAYS = 250;

// Every record of the flash copy the card's of the same span, in its own place; the count, -1 if one is not
static int32_t flash_records_right(const uint32_t start, const uint32_t days) {
    char cardPath[DATA_PATH_LENGTH];
    char flashPath[DATA_PATH_LENGTH];
    data_copy_path(0, FILE_NAME_JUPITER_ECLIPSES, cardPath, sizeof(cardPath));
    data_copy_path(DATA_SET_SD_COPIES, FILE_NAME_JUPITER_ECLIPSES, flashPath, sizeof(flashPath));

    const int card = open(cardPath, O_RDONLY);
    const int flash = open(flashPath, O_RDONLY);
    EclipsesHeader header;
    EclipseRecord cardRecord;
    EclipseRecord flashRecord;
    header.setFileDescriptor(card);
    header.reset();
    header.read();
    cardRecord.setFileDescriptor(card);
    flashRecord.setFileDescriptor(flash);
    int32_t right = card >= 0 && flash >= 0 && header.getState() == RecordState::Synced ? 0 : -1;

    for (uint32_t n = 0; right >= 0 && n < header.getNumEvents(); n++) {
        cardRecord.reset();
        cardRecord.readAt(n);
        const double date = cardRecord.getJulianDate();

        if (date < start || date >= start + days) {
            continue;
        }

        flashRecord.reset();
        flashRecord.readAt((uint32_t) right);
        const bool same = flashRecord.getState() == RecordState::Synced && flashRecord.getJulianDate() == date &&
                          flashRecord.getOrder() == right && flashRecord.getEvent() == cardRecord.getEvent() &&
                          flashRecord.getBefore() == cardRecord.getBefore() &&
                          flashRecord.getAfter() == cardRecord.getAfter();
        right = same ? right + 1 : -1;
    }

    if (card >= 0) {
        close(card);
    }

    if (flash >= 0) {
        close(flash);
    }

    return right;
}

// A byte of a copy flipped
static bool damage_eclipses(const uint8_t copy, const off_t position) {
    char path[DATA_PATH_LENGTH];
    const bool pathMade = data_copy_path(copy, FILE_NAME_JUPITER_ECLIPSES, path, sizeof(path));
    const int descriptor = pathMade ? open(path, O_RDWR) : -1;
    uint8_t byte = 0;

    if (descriptor < 0) {
        return false;
    }

    const bool read_ = lseek(descriptor, position, SEEK_SET) == position && read(descriptor, &byte, 1) == 1;
    byte ^= 0xFF;
    const bool written = read_ && lseek(descriptor, position, SEEK_SET) == position &&
                         write(descriptor, &byte, 1) == 1;
    close(descriptor);

    return written;
}

void test_eclipse_copies(self_test_t *test) {
    const uint8_t flash = DATA_SET_SD_COPIES;
    uint32_t cardStart = 0;
    uint32_t cardDays = 0;
    const bool spanned = eclipseCalendar.span(0, &cardStart, &cardDays);

    if (!check_true(test, "eclipses: the card's copies to make the flash copy from",
                    spanned && cardDays > ECLIPSE_FIRST_DAY + ECLIPSE_DAYS)) {
        return;
    }

    const uint32_t start = cardStart + ECLIPSE_FIRST_DAY;
    uint32_t expected = 0;
    const bool counted = eclipseCalendar.countElsewhere(flash, start, ECLIPSE_DAYS, &expected);
    const bool rebuilt = eclipseCalendar.respan(flash, start, ECLIPSE_DAYS);
    check_true(test, "eclipses: the flash copy rebuilt with days of its own, every record sound", counted && rebuilt);

    uint32_t flashStart = 0;
    uint32_t flashDays = 0;
    const bool flashSpanned = eclipseCalendar.span(flash, &flashStart, &flashDays);
    check_true(test, "eclipses: the flash copy's span the one chosen",
               flashSpanned && flashStart == start && flashDays == ECLIPSE_DAYS);
    check_near(test, "eclipses: the flash copy's records the card's of those days, each in its own place",
               flash_records_right(start, ECLIPSE_DAYS), expected, 0, "");

    // A record in the middle of the flash copy, repaired from the card's, where it has another place
    const off_t place = (off_t) (EclipsesHeader::bufferLength + expected / 2 * EclipseRecord::bufferLength + 5);
    const bool damaged = damage_eclipses(flash, place);

    if (check_true(test, "eclipses: a record of the flash copy damaged on purpose", damaged)) {
        check_true(test, "eclipses: the damage found", flash_records_right(start, ECLIPSE_DAYS) < 0);
        const bool repaired = eclipseCalendar.repair(flash);
        check_true(test, "eclipses: the flash copy repaired", repaired);
        check_near(test, "eclipses: the flash copy's records as before", flash_records_right(start, ECLIPSE_DAYS),
                   expected, 0, "");
    }

    test_note(test, "the one ER1420 line after this is expected");

    // No copy but the flash's spans more than the card's: refused, the flash copy left as it is
    const bool beyond = eclipseCalendar.respan(flash, cardStart + cardDays - 1, 100);
    check_true(test, "eclipses: days beyond the card's refused, the flash copy as it was",
               !beyond && flash_records_right(start, ECLIPSE_DAYS) == (int32_t) expected);
}
