#include "eclipse_calendar.h"
#include "stars_calc.h"
#include <logging.h>

static constexpr double SECONDS_PER_DAY = 86400;

uint32_t eclipses_records(const EclipsesHeader &header) {
    return header.getNumEvents();
}

const char *jupiter_moon_name(const uint8_t moon) {
    static const char *const NAMES[] = { "Io", "Europa", "Ganymede", "Callisto" };

    return moon >= MOON_IO && moon <= MOON_CALLISTO ? NAMES[moon - MOON_IO] : "?";
}

static uint8_t moon_of(const EclipseRecord &record) {
    return record.getEvent() & JUPITER_ECLIPSES_MOON_BITS;
}

static bool reappears_in(const EclipseRecord &record) {
    return (record.getEvent() & JUPITER_ECLIPSES_REAPPEARS_BIT) != 0;
}

bool eclipse_record_possible(const EclipseRecord &record) {
    const uint8_t moon = moon_of(record);
    const bool known = moon >= MOON_IO && moon <= MOON_CALLISTO &&
                       (record.getEvent() & ~(JUPITER_ECLIPSES_MOON_BITS | JUPITER_ECLIPSES_REAPPEARS_BIT)) == 0;
    const uint8_t changed = record.getBefore() ^ record.getAfter();
    const uint8_t lit = reappears_in(record) ? record.getAfter() : record.getBefore();
    const bool onePlace = changed != 0 && (changed & (changed - 1)) == 0;

    return known && onePlace && (lit & changed) != 0;
}

// The time of a Julian date, to the nearest second
static timepoint_t time_at(const double julianDate) {
    timepoint_t time;
    // A Julian day begins at noon; a date, half a day before
    const double sinceMidnight = julianDate + 0.5;
    uint32_t day = (uint32_t) floor(sinceMidnight);
    uint32_t seconds = (uint32_t) lround((sinceMidnight - day) * SECONDS_PER_DAY);

    if (seconds >= (uint32_t) SECONDS_PER_DAY) {
        seconds -= (uint32_t) SECONDS_PER_DAY;
        day++;
    }

    calendar_date_of(day, &time.year, &time.month, &time.day);
    time.hour = seconds / 3600;
    time.minute = seconds / 60 % 60;
    time.second = seconds % 60;
    compute_julian_date(&time);

    return time;
}

static bool in_span(const EclipsesHeader &header, const double julianDate) {
    const double start = header.getJulianStart();

    return julianDate >= start && julianDate < start + header.getNumDays();
}


EclipseCalendar::EclipseCalendar()
    : file(FILE_NAME_JUPITER_ECLIPSES, FILE_TYPE_JUPITER_ECLIPSES, EclipseRecord::bufferLength, eclipses_records) {
}

void EclipseCalendar::begin() {
    session = true;
}

void EclipseCalendar::end() {
    file.close();
    session = false;
}

/*
 * In the copy open, the place of the first eclipse at or after a Julian date, the count of eclipses if there is none:
 * by halving, as they are in order. A record not sound is passed over for the next that is
 */
uint32_t EclipseCalendar::placeInOpenCopy(const double julianDate) {
    uint32_t low = 0;
    uint32_t high = file.header.getNumEvents();

    while (low < high) {
        const uint32_t middle = low + (high - low) / 2;
        uint32_t at = middle;

        while (at < high && !file.readOpenCopy(searched, at)) {
            at++;
        }

        if (at < high && searched.getJulianDate() < julianDate) {
            low = at + 1;
        } else {
            high = middle;
        }
    }

    return low;
}

bool EclipseCalendar::take(const RecordState found, eclipse_t *eclipse) {
    if (!session) {
        file.close();
    }

    if (found == RecordState::Corrupt) {
        LOG_ERROR("ER1419", "An eclipse of Jupiter's moons: no copy holds it sound");
        return false;
    }

    if (found != RecordState::Synced) {
        return false;
    }

    *eclipse = eclipse_t();
    eclipse->julianDate = record.getJulianDate();
    eclipse->time = time_at(eclipse->julianDate);
    eclipse->moon = moon_of(record);
    eclipse->reappears = reappears_in(record);
    eclipse->before = record.getBefore();
    eclipse->after = record.getAfter();

    return true;
}

bool EclipseCalendar::next(const double julianDate, eclipse_t *eclipse) {
    const RecordState found = file.read(record, [this, julianDate](const EclipsesHeader &header) -> uint32_t {
        const uint32_t place = in_span(header, julianDate) ? placeInOpenCopy(julianDate) : header.getNumEvents();

        return place < header.getNumEvents() ? place : NOT_IN_COPY;
    });

    return take(found, eclipse);
}

bool EclipseCalendar::previous(const double julianDate, eclipse_t *eclipse) {
    const RecordState found = file.read(record, [this, julianDate](const EclipsesHeader &header) -> uint32_t {
        const uint32_t place = in_span(header, julianDate) ? placeInOpenCopy(julianDate) : 0;

        return place > 0 ? place - 1 : NOT_IN_COPY;
    });

    return take(found, eclipse);
}

// The same event in the source copy, which is the one open: the index there of the one at index in the target
uint32_t EclipseCalendar::translate(const EclipsesHeader &target, const uint32_t index, const EclipsesHeader &source) {
    if (target.sameContent(source)) {
        return index;
    }

    const uint32_t start = target.getJulianStart();

    if (!in_span(source, start)) {
        return NOT_IN_COPY;
    }

    if (file.copyOpen() != offsetCopy || start != offsetStart) {
        offset = placeInOpenCopy(start);
        offsetCopy = file.copyOpen();
        offsetStart = start;
    }

    const uint32_t place = offset + index;
    const bool spanned = place < source.getNumEvents() && file.readOpenCopy(searched, place) &&
                         in_span(target, searched.getJulianDate());

    return spanned ? place : NOT_IN_COPY;
}

bool EclipseCalendar::repair(const uint8_t copy) {
    offsetCopy = -1;

    return file.repair(copy, record, [this](const EclipsesHeader &target, const uint32_t index,
                                            const EclipsesHeader &source) -> uint32_t {
        return translate(target, index, source);
    });
}

bool EclipseCalendar::repairHeaderCopies(const uint8_t copy) {
    return file.repairHeaderCopies(copy);
}

bool EclipseCalendar::span(const uint8_t copy, uint32_t *julianStart, uint32_t *days) {
    bool found = false;

    for (uint8_t other = 0; other < DATA_COPIES && !found; other++) {
        found = same_data_set(copy, other) && file.open(other);
    }

    *julianStart = found ? file.header.getJulianStart() : 0;
    *days = found ? file.header.getNumDays() : 0;

    if (!session) {
        file.close();
    }

    return found;
}

// Opens the first copy of another set than that of copy whose span holds the days from julianStart
bool EclipseCalendar::spanningElsewhere(const uint8_t copy, const uint32_t julianStart, const uint32_t days) {
    for (uint8_t other = 0; other < DATA_COPIES; other++) {
        const bool opened = !same_data_set(copy, other) && file.open(other);

        if (!opened) {
            continue;
        }

        const uint32_t start = file.header.getJulianStart();
        const bool spans = julianStart >= start && julianStart + days <= start + file.header.getNumDays();

        if (spans) {
            return true;
        }
    }

    return false;
}

bool EclipseCalendar::countElsewhere(const uint8_t copy, const uint32_t julianStart, const uint32_t days,
                                     uint32_t *count) {
    const bool spanned = spanningElsewhere(copy, julianStart, days);
    *count = spanned ? placeInOpenCopy(julianStart + days) - placeInOpenCopy(julianStart) : 0;

    if (!session) {
        file.close();
    }

    return spanned;
}

bool EclipseCalendar::respan(const uint8_t copy, const uint32_t julianStart, const uint16_t days) {
    const bool spanned = spanningElsewhere(copy, julianStart, days);

    if (!spanned) {
        file.close();
        LOG_ERROR("ER1420", "No other copy of the eclipses spans %u days from %lu, to rebuild a copy from",
                  (unsigned) days, (unsigned long) julianStart);
        return false;
    }

    const uint32_t events = placeInOpenCopy(julianStart + days) - placeInOpenCopy(julianStart);
    EclipsesHeader header = file.header;
    file.close();
    header.setJulianStart(julianStart);
    header.setNumDays(days);
    header.setNumEvents((uint16_t) events);

    offsetCopy = -1;
    const bool rebuilt = file.respan(copy, header, record, [this](const EclipsesHeader &target, const uint32_t index,
                                                                  const EclipsesHeader &source) -> uint32_t {
        return translate(target, index, source);
    });
    file.close();

    return rebuilt;
}


EclipseCalendar eclipseCalendar = EclipseCalendar();
