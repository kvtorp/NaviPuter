#include "ephemeris_files.h"

// Record bodies

float PlanetsRecord::getXCoefficient(const int order) const {
    if (order < 0 || order > CHEBYSHEV_DEGREE) {
        return 0;
    }

    return getCoefficient(0, order);
}


float PlanetsRecord::getYCoefficient(const int order) const {
    if (order < 0 || order > CHEBYSHEV_DEGREE) {
        return 0;
    }

    return getCoefficient(1, order);
}


float PlanetsRecord::getZCoefficient(const int order) const {
    if (order < 0 || order > CHEBYSHEV_DEGREE) {
        return 0;
    }

    return getCoefficient(2, order);
}


// Record counts

uint32_t star_catalogue_records(const StarCatalogueHeader &header) {
    return header.getNumStars();
}

uint32_t star_positions_records(const StarPositionsHeader &header) {
    return (uint32_t) header.getNumStars() * header.getNumYears();
}

uint32_t solar_catalogue_records(const SolarCatalogHeader &header) {
    return header.getNumObjects();
}

uint32_t planets_records(const PlanetsHeader &header) {
    return EPHEMERIS_BODIES * header.getNumDays();
}


// Files

SolarSystemEphemeris::SolarSystemEphemeris()
    : file(FILE_NAME_SOLAR_EPHEMERIS, FILE_TYPE_SOLAR_EPHEMERIS, PlanetsRecord::bufferLength, planets_records),
      record(file.header) {
}


void SolarSystemEphemeris::begin() {
    sessions++;
}

// One that was not begun closes the copy all the same
void SolarSystemEphemeris::end() {
    sessions = sessions > 0 ? sessions - 1 : 0;

    if (sessions == 0) {
        file.close();
    }
}

void SolarSystemEphemeris::getCoefficients(const uint8_t body, const timepoint_t timepoint, coefficient_result *result) {
    *result = {};
    result->state = RecordState::Empty;

    if (!IS_SOLAR(body)) {
        result->state = RecordState::OutOfBounds;
        return;
    }

    const uint32_t day = timepoint.julianDay;
    const RecordState found = file.read(record, [body, day](const PlanetsHeader &header) -> uint32_t {
        const uint32_t start = header.getJulianStart();
        const bool spanned = day >= start && day - start < header.getNumDays();

        return spanned ? (uint32_t) SOLAR_INDEX(body) * header.getNumDays() + (day - start) : NOT_IN_COPY;
    });

    if (sessions == 0) {
        file.close();
    }

    if (found == RecordState::OutOfBounds) {
        LOG_ERROR("ER0308", "Day %lu is outside the span of every copy of the planet file", (unsigned long) day);
        result->state = RecordState::OutOfBounds;
        return;
    }

    if (found != RecordState::Synced) {
        LOG_ERROR("ER0309", "Planet record of body %u, day %lu: no copy holds it sound", (unsigned) body,
                  (unsigned long) day);
        result->state = RecordState::Corrupt;
        return;
    }

    for (int i = 0; i <= CHEBYSHEV_DEGREE; i++) {
        result->coefficients.xCoefficients[i] = record.getXCoefficient(i);
        result->coefficients.yCoefficients[i] = record.getYCoefficient(i);
        result->coefficients.zCoefficients[i] = record.getZCoefficient(i);
    }

    result->state = RecordState::Synced;
}


// The same body and day in the source copy, the day counted from the source's start: the spans may differ
static uint32_t planets_translate(const PlanetsHeader &target, const uint32_t index, const PlanetsHeader &source) {
    const uint32_t targetDays = target.getNumDays();

    if (targetDays == 0) {
        return NOT_IN_COPY;
    }

    const uint32_t body = index / targetDays;
    const int64_t day = (int64_t) target.getJulianStart() + index % targetDays - (int64_t) source.getJulianStart();
    const bool spanned = day >= 0 && day < (int64_t) source.getNumDays();

    return spanned ? body * source.getNumDays() + (uint32_t) day : NOT_IN_COPY;
}

bool SolarSystemEphemeris::repair(const uint8_t copy) {
    return file.repair(copy, record, planets_translate);
}

bool SolarSystemEphemeris::repairHeaderCopies(const uint8_t copy) {
    return file.repairHeaderCopies(copy);
}

bool SolarSystemEphemeris::span(const uint8_t copy, uint32_t *julianStart, uint32_t *days) {
    bool found = false;

    for (uint8_t other = 0; other < DATA_COPIES && !found; other++) {
        found = same_data_set(copy, other) && file.open(other);
    }

    *julianStart = found ? file.header.getJulianStart() : 0;
    *days = found ? file.header.getNumDays() : 0;

    if (sessions == 0) {
        file.close();
    }

    return found;
}

bool SolarSystemEphemeris::respan(const uint8_t copy, const uint32_t julianStart, const uint16_t days) {
    // A sound header of the file, for what is not its span
    const bool opened = file.openAny();

    if (!opened) {
        return false;
    }

    PlanetsHeader span = file.header;
    file.close();
    span.setJulianStart(julianStart);
    span.setNumDays(days);

    const bool rebuilt = file.respan(copy, span, record, planets_translate);
    file.close();

    return rebuilt;
}


SolarSystemEphemeris solarSystemEphemeris = SolarSystemEphemeris();


StarPositions::StarPositions()
    : file(FILE_NAME_STAR_POSITIONS, FILE_TYPE_STAR_POSITIONS, StarPositionsRecord::bufferLength,
           star_positions_records),
      record(file.header) {
}


void StarPositions::begin() {
    session = true;
}

void StarPositions::end() {
    file.close();
    session = false;
}

position_result StarPositions::getPosition(const uint8_t star, const uint32_t year) {
    position_result result = {};
    result.state = RecordState::Corrupt;

    if (!IS_STAR(star)) {
        LOG_ERROR("ER0313", "Body is not a star");
        return result;
    }

    const uint8_t starIndex = STAR_INDEX(star);
    const RecordState found = file.read(record, [starIndex, year](const StarPositionsHeader &header) -> uint32_t {
        const uint32_t start = header.getStartYear();
        const bool spanned = starIndex < header.getNumStars() && year >= start && year - start < header.getNumYears();

        return spanned ? (uint32_t) starIndex * header.getNumYears() + (year - start) : NOT_IN_COPY;
    });

    if (!session) {
        file.close();
    }

    if (found == RecordState::OutOfBounds) {
        LOG_ERROR("ER0314", "Star %u, year %lu: in no copy of the star positions", (unsigned) starIndex,
                  (unsigned long) year);
        result.state = RecordState::OutOfBounds;
        return result;
    }

    if (found != RecordState::Synced) {
        LOG_ERROR("ER0317", "Star position of star %u, year %lu: no copy holds it sound", (unsigned) starIndex,
                  (unsigned long) year);
        return result;
    }

    result.state = RecordState::Synced;
    result.direction = {.x = record.getX(), .y = record.getY(), .z = record.getZ()};
    result.distance = record.getDistance();

    return result;
}


// The same star and year in the source copy, the year counted from the source's start: the spans may differ
static uint32_t star_positions_translate(const StarPositionsHeader &target, const uint32_t index,
                                         const StarPositionsHeader &source) {
    const uint32_t targetYears = target.getNumYears();

    if (targetYears == 0) {
        return NOT_IN_COPY;
    }

    const uint32_t star = index / targetYears;
    const int64_t year = (int64_t) target.getStartYear() + index % targetYears - (int64_t) source.getStartYear();
    const bool spanned = star < source.getNumStars() && year >= 0 && year < (int64_t) source.getNumYears();

    return spanned ? star * source.getNumYears() + (uint32_t) year : NOT_IN_COPY;
}

bool StarPositions::repair(const uint8_t copy) {
    return file.repair(copy, record, star_positions_translate);
}

bool StarPositions::repairHeaderCopies(const uint8_t copy) {
    return file.repairHeaderCopies(copy);
}


HeavenlyBodies::HeavenlyBodies()
    : stars(FILE_NAME_STAR_CATALOGUE, FILE_TYPE_STAR_CATALOGUE, StarCatalogueRecord::bufferLength,
            star_catalogue_records),
      solar(FILE_NAME_SOLAR_CATALOGUE, FILE_TYPE_SOLAR_CATALOGUE, SolarCatalogBody::bufferLength,
            solar_catalogue_records) {
}

file_string HeavenlyBodies::getName(const uint8_t body) {
    file_string result = {};
    strncpy(result.buffer, "?", FILE_STRING_LENGTH);

    const bool starFound = IS_STAR(body) && readStar(STAR_INDEX(body), starRecord);

    if (starFound) {
        result = starRecord.getStarName();
    }

    const bool solarFound = IS_SOLAR(body) && readSolarBody(SOLAR_INDEX(body), solarRecord);

    if (solarFound) {
        result = solarRecord.getName();
    }

    return result;
}

uint32_t HeavenlyBodies::countStars() {
    const bool opened = stars.openAny();
    const uint32_t count = opened ? stars.header.getNumStars() : 0;
    stars.close();

    return count;
}

uint32_t HeavenlyBodies::countSolarBodies() {
    const bool opened = solar.openAny();
    const uint32_t count = opened ? solar.header.getNumObjects() : 0;
    solar.close();

    return count;
}

bool HeavenlyBodies::readStar(const uint8_t starIndex, StarCatalogueRecord &record) {
    const RecordState found = stars.read(record, [starIndex](const StarCatalogueHeader &header) -> uint32_t {
        return starIndex < header.getNumStars() ? starIndex : NOT_IN_COPY;
    });
    stars.close();

    if (found != RecordState::Synced) {
        LOG_ERROR("ER0395", "Star %u: no copy of the star catalogue holds it sound", (unsigned) starIndex);
        return false;
    }

    return true;
}

bool HeavenlyBodies::readSolarBody(const uint8_t solarIndex, SolarCatalogBody &record) {
    const RecordState found = solar.read(record, [solarIndex](const SolarCatalogHeader &header) -> uint32_t {
        return solarIndex < header.getNumObjects() ? solarIndex : NOT_IN_COPY;
    });
    solar.close();

    if (found != RecordState::Synced) {
        LOG_ERROR("ER0396", "Solar system body %u: no copy of the solar catalogue holds it sound", (unsigned) solarIndex);
        return false;
    }

    return true;
}

bool HeavenlyBodies::repairStars(const uint8_t copy) {
    return stars.repair(copy, starRecord, DataFile<StarCatalogueHeader>::sameHeader);
}

bool HeavenlyBodies::repairSolar(const uint8_t copy) {
    return solar.repair(copy, solarRecord, DataFile<SolarCatalogHeader>::sameHeader);
}

bool HeavenlyBodies::repairHeaderCopies(const uint8_t copy) {
    const bool starsRepaired = stars.repairHeaderCopies(copy);
    const bool solarRepaired = solar.repairHeaderCopies(copy);

    return starsRepaired && solarRepaired;
}

uint32_t HeavenlyBodies::firstReadsFailed() const {
    return stars.allFirstReadsFailed() + solar.allFirstReadsFailed();
}

uint32_t HeavenlyBodies::readsAgainFailed() const {
    return stars.allReadsAgainFailed() + solar.allReadsAgainFailed();
}


StarPositions starPositions = StarPositions();
HeavenlyBodies starNames = HeavenlyBodies();
