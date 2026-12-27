//
// The web view's logs and voyage (todo 4.1 and 4.2, info/web-view.md), worked out on the device from its own files
// with its own code, as JSON: the time log with the watch's error at each time sight and its rate, and the result log,
// the voyage's positions with the sights behind each
//

#include "device_ui.h"
#include <web_server.h>
#include <result_log.h>
#include <stars_calc.h>
#include <ephemeris_files.h>
#include <records.h>
#include <logging.h>
#include <self_test.h>
#include <cJSON.h>
#include <math.h>
#include <string.h>
#include <memory>
#include <new>

static constexpr double DEGREES = 180.0 / M_PI;

// Text as the inside of a JSON string: a quote, a backslash or a control character, which no name the device keeps
// has, made a question mark rather than escaped
static void json_plain(char *out, const size_t size, const char *text) {
    size_t at = 0;

    for (const char *c = text; *c != '\0' && at + 1 < size; c++) {
        out[at++] = *c == '"' || *c == '\\' || (uint8_t) *c < 0x20 ? '?' : *c;
    }

    out[at] = '\0';
}

// A body's name as the device numbers bodies, plain for JSON
static void body_name(char *out, const size_t size, const uint8_t body) {
    const file_string name = starNames.getName(body);
    json_plain(out, size, name.buffer);
}

// A time to the second as ISO text, "2026-12-27 01:45:31"; empty for none
static void time_text(char *out, const size_t size, const timepoint_t &time) {
    if (time.year == 0) {
        out[0] = '\0';
        return;
    }

    snprintf(out, size, "%04lu-%02lu-%02lu %02lu:%02lu:%02lu", (unsigned long) time.year, (unsigned long) time.month,
             (unsigned long) time.day, (unsigned long) time.hour, (unsigned long) time.minute,
             (unsigned long) time.second);
}


// ************** The watch's rate

/*
 * The watch's error at each time found, seconds the watch was ahead, against the time found, as a straight line by
 * least squares: the rate in seconds a day and the error at the last time. One point gives the error alone; none,
 * nothing. Times in days from the first, so that the Julian dates' size costs no precision
 */
watch_rate_t fit_watch_rate(const double *julianDates, const double *errors, const size_t count) {
    watch_rate_t fit;
    fit.points = count;

    if (count == 0) {
        return fit;
    }

    const double first = julianDates[0];
    double sumX = 0;
    double sumY = 0;

    for (size_t n = 0; n < count; n++) {
        sumX += julianDates[n] - first;
        sumY += errors[n];
    }

    const double meanX = sumX / (double) count;
    const double meanY = sumY / (double) count;
    double sxx = 0;
    double sxy = 0;
    double last = 0;

    for (size_t n = 0; n < count; n++) {
        const double x = julianDates[n] - first;
        sxx += (x - meanX) * (x - meanX);
        sxy += (x - meanX) * (errors[n] - meanY);
        last = x > last ? x : last;
    }

    fit.spanDays = last;
    // Under an hour apart, the sights tell an error, not a rate
    fit.rated = count >= 2 && last >= 1.0 / 24 && sxx > 0;
    fit.secondsPerDay = fit.rated ? sxy / sxx : 0;
    fit.errorAtLast = meanY + fit.secondsPerDay * (last - meanX);

    double squares = 0;

    for (size_t n = 0; n < count; n++) {
        const double x = julianDates[n] - first;
        const double residual = errors[n] - (meanY + fit.secondsPerDay * (x - meanX));
        squares += residual * residual;
    }

    fit.rms = sqrt(squares / (double) count);
    return fit;
}


// ************** /api/times: the time log

static const char *time_outcome(const uint8_t outcome) {
    switch (outcome) {
        case 0: return "found";
        case 1: return "a body not placed";
        case 2: return "too slow to time";
        case 3: return "not found";
        default: return "the Moon to itself";
    }
}

static const char *place_source(const uint8_t source) {
    switch (source) {
        case 1: return "origin";
        case 2: return "destination";
        case 3: return "fix";
        case 4: return "waypoint";
        default: return "";
    }
}

// The most sights the rate is fitted to: the latest, as a watch's rate drifts with the temperature over a voyage
static constexpr size_t RATE_MOST_POINTS = 64;

/*
 * The time log of the history in use: every time sight with the watch's time, the time found and the watch's error, in
 * the order taken; then the watch's rate fitted to the sights that found a time
 */
static void send_times() {
    const uint8_t place = result_log_history();
    ArchiveFile<TimeRecord> &log = time_log_at(place);
    const bool placed = log.setPlace(place);
    const bool present = placed && file_exists(log.path());
    const bool opened = present && log.open(false);
    const uint32_t count = opened ? log.getCount() : 0;

    static double julianDates[RATE_MOST_POINTS];
    static double errors[RATE_MOST_POINTS];
    size_t points = 0;

    char path[DATA_PATH_LENGTH];
    json_plain(path, sizeof(path), placed ? log.path() : "");
    char line[640];
    snprintf(line, sizeof(line), "{\"place\":%u,\"path\":\"%s\",\"present\":%s,\"entries\":[", (unsigned) place + 1,
             path, opened ? "true" : "false");
    web_reply_begin("application/json");
    web_reply(line);

    for (uint32_t n = 0; n < count; n++) {
        time_entry_t entry;

        if (!log.get(n, &entry)) {
            LOG_ERROR("ER2015", "Web: line %lu of the time log could not be read", (unsigned long) n);
            continue;
        }

        compute_julian_date(&entry.watch);
        const bool found = entry.outcome == 0 && entry.found.year != 0;

        if (found) {
            compute_julian_date(&entry.found);
        }

        const double error = found ? (entry.watch.julianDate - entry.found.julianDate) * 86400.0 : 0;

        // The latest RATE_MOST_POINTS, shifted down as more come
        if (found && points == RATE_MOST_POINTS) {
            memmove(julianDates, julianDates + 1, sizeof(double) * (RATE_MOST_POINTS - 1));
            memmove(errors, errors + 1, sizeof(double) * (RATE_MOST_POINTS - 1));
            points--;
        }

        if (found) {
            julianDates[points] = entry.found.julianDate;
            errors[points] = error;
            points++;
        }

        char body[FILE_STRING_LENGTH + 1];
        char placeName[FILE_STRING_LENGTH + 1];
        char watch[24];
        char foundText[24];
        body_name(body, sizeof(body), entry.body);
        json_plain(placeName, sizeof(placeName), entry.placeName.buffer);
        time_text(watch, sizeof(watch), entry.watch);
        time_text(foundText, sizeof(foundText), entry.found);

        snprintf(line, sizeof(line),
                 "%s{\"line\":%lu,\"method\":\"lunar distance\",\"body\":\"%s\",\"watch\":\"%s\",\"watchJulianDate\":%.6f,"
                 "\"outcome\":\"%s\",\"found\":%s,\"foundTime\":\"%s\",\"foundJulianDate\":%.6f,\"errorSeconds\":%s,"
                 "\"measured\":%.4f,\"indexCorrectionMinutes\":%.2f,\"farLimb\":%s,\"placeSource\":\"%s\","
                 "\"placeName\":\"%s\",\"latitude\":%.4f,\"longitude\":%.4f,\"rateMinutesPerHour\":%.3f,"
                 "\"positionSeconds\":%.1f}",
                 n > 0 ? "," : "", (unsigned long) n, body, watch, entry.watch.julianDate, time_outcome(entry.outcome),
                 found ? "true" : "false", foundText, found ? entry.found.julianDate : 0.0,
                 found ? String(error, 1).c_str() : "null", entry.measured * DEGREES,
                 entry.indexCorrection * DEGREES * 60, entry.farLimb ? "true" : "false",
                 place_source(entry.placeSource), placeName, entry.latitude, entry.longitude,
                 entry.rate * DEGREES * 60 * 3600, entry.positionSeconds);
        web_reply(line);
    }

    if (opened) {
        log.close();
    }

    const watch_rate_t rate = fit_watch_rate(julianDates, errors, points);
    snprintf(line, sizeof(line),
             "],\"rate\":{\"points\":%u,\"rated\":%s,\"secondsPerDay\":%.3f,\"errorAtLast\":%.1f,\"spanDays\":%.3f,"
             "\"rms\":%.1f}}", (unsigned) rate.points, rate.rated ? "true" : "false", rate.secondsPerDay,
             rate.errorAtLast, rate.spanDays, rate.rms);
    web_reply(line);
    web_reply_end();
    LOG_STATUS("Web: the time log, %lu sights, %u found", (unsigned long) count, (unsigned) points);
}


// ************** /api/voyage: the result log

static const char *fix_outcome(const int outcome) {
    switch (outcome) {
        case fix_result_t::CONVERGED: return "fix";
        case fix_result_t::DIVERGED: return "diverged";
        case fix_result_t::RUN_TOO_LONG: return "run too long";
        default: return "no fix";
    }
}

static const char *fix_shape(const int shape) {
    switch (shape) {
        case fix_result_t::TOO_FEW_TO_JUDGE: return "too few to judge";
        case fix_result_t::CONSISTENT: return "consistent";
        case fix_result_t::HEAVY_TAIL: return "heavy tail";
        case fix_result_t::MOON_OFF: return "Moon off";
        default: return "";
    }
}

static const char *sight_state(const uint8_t state) {
    switch (state) {
        case observation_t::COMPLETE: return "used";
        case observation_t::INACCURATE: return "inaccurate";
        case observation_t::SUSPECT: return "suspect";
        case observation_t::EXCLUDED: return "excluded";
        case observation_t::ERROR: return "error";
        default: return "incomplete";
    }
}

// The history's result log in use, while an answer is made from it
static ResultLog *voyageLog = nullptr;

// One result as JSON, without the comma before it
static void reply_result(const uint32_t index, const result_entry_t &entry) {
    const fix_result_t &fix = entry.fix;
    char earliest[24];
    char fixTime[24];
    char line[720];
    time_text(earliest, sizeof(earliest), entry.earliestObservation);
    time_text(fixTime, sizeof(fixTime), fix.fixTime);
    const bool placed = fix.outcome == fix_result_t::CONVERGED;

    snprintf(line, sizeof(line),
             "{\"index\":%lu,\"earliest\":\"%s\",\"fixTime\":\"%s\",\"outcome\":\"%s\",\"placed\":%s,\"shape\":\"%s\","
             "\"legendary\":%s,\"latitude\":%.6f,\"longitude\":%.6f,\"cep50\":%.3f,\"cep75\":%.3f,"
             "\"shapeRatio\":%.3f,\"sights\":%lu,\"used\":%lu,\"suspect\":%lu,\"inaccurate\":%lu,\"intercepts\":%lu,"
             "\"pool\":%lu,\"averaged\":%lu,\"iterations\":%lu,\"runCourse\":%.1f,\"runSpeed\":%.2f,"
             "\"runDistance\":%.2f,\"observations\":%lu}",
             (unsigned long) index, earliest, fixTime, fix_outcome(fix.outcome), placed ? "true" : "false",
             fix_shape(fix.shape), fix.legendary ? "true" : "false", fix.position.latitude, fix.position.longitude,
             fix.cep50, fix.cep75, fix.shapeRatio, (unsigned long) fix.sightCount, (unsigned long) fix.usedCount,
             (unsigned long) fix.suspectCount, (unsigned long) fix.inaccurateCount,
             (unsigned long) fix.interceptCount, (unsigned long) fix.poolCount, (unsigned long) fix.selectedCount,
             (unsigned long) fix.iterations, fix.runCourse, fix.runSpeed, fix.runDistance,
             (unsigned long) entry.observationCount);
    web_reply(line);
}

// The sights of one result, as they were at its calculation: what was typed, and the almanac's and reduction's values,
// GHA and declination among them, for the navigator to redo it by hand
static void reply_sights(const result_entry_t &entry) {
    char line[720];
    web_reply(",\"sights\":[");

    for (uint32_t k = 0; k < entry.observationCount; k++) {
        result_observation_t o;

        if (!voyageLog->observations.get(entry.firstObservation + k, &o)) {
            LOG_ERROR("ER2016", "Web: sight %lu of a result could not be read", (unsigned long) k);
            continue;
        }

        char body[FILE_STRING_LENGTH + 1];
        char time[24];
        body_name(body, sizeof(body), o.body);
        time_text(time, sizeof(time), o.time);

        snprintf(line, sizeof(line),
                 "%s{\"number\":%lu,\"state\":\"%s\",\"body\":\"%s\",\"time\":\"%s\",\"sextant\":%.4f,\"limb\":%d,"
                 "\"indexMinutes\":%.2f,\"heightOfEye\":%.2f,\"observedAltitude\":%.4f,\"azimuth\":%.2f,"
                 "\"greenwichHourAngle\":%.4f,\"declination\":%.4f,\"rightAscensionHours\":%.5f,\"residual\":%.2f}",
                 k > 0 ? "," : "", (unsigned long) o.number, sight_state(o.state), body, time, o.rawSight * DEGREES,
                 (int) o.limb, o.indexCompensation * DEGREES * 60, o.heightOfEye, o.observedAltitude * DEGREES,
                 o.azimuth * DEGREES, o.greenwichHourAngle * DEGREES, o.declination * DEGREES,
                 o.rightAscension * DEGREES / 15, o.residual);
        web_reply(line);
    }

    web_reply("]");
}

/*
 * The result log of the history in use: every result in the order calculated, its position and spread. With
 * ?result=<index>, that result alone with its sights
 */
static void send_voyage() {
    char asked[16] = {};
    const bool one = web_argument("result", asked, sizeof(asked));
    const uint32_t wanted = one ? (uint32_t) strtoul(asked, nullptr, 10) : 0;
    const uint8_t place = result_log_history();

    voyageLog = &resultLogs[place];
    const bool present = voyageLog->exists();
    const bool opened = present && voyageLog->begin();
    const uint32_t count = opened ? voyageLog->results.getCount() : 0;

    if (one && wanted >= count) {
        if (opened) {
            voyageLog->end();
        }

        web_reply_error(404, "No such result");
        return;
    }

    char line[96];
    snprintf(line, sizeof(line), "{\"place\":%u,\"present\":%s,\"count\":%lu,", (unsigned) place + 1,
             opened ? "true" : "false", (unsigned long) count);
    web_reply_begin("application/json");
    web_reply(line);

    if (one) {
        result_entry_t entry;
        const bool read = voyageLog->results.get(wanted, &entry);
        web_reply("\"result\":");

        if (read) {
            reply_result(wanted, entry);
            reply_sights(entry);
        } else {
            LOG_ERROR("ER2017", "Web: result %lu could not be read", (unsigned long) wanted);
            web_reply("null");
        }
    } else {
        web_reply("\"results\":[");

        for (uint32_t n = 0; n < count; n++) {
            result_entry_t entry;

            if (!voyageLog->results.get(n, &entry)) {
                LOG_ERROR("ER2017", "Web: result %lu could not be read", (unsigned long) n);
                continue;
            }

            if (n > 0) {
                web_reply(",");
            }

            reply_result(n, entry);
        }

        web_reply("]");
    }

    web_reply("}");
    web_reply_end();

    if (opened) {
        voyageLog->end();
    }

    LOG_STATUS("Web: the voyage, %lu results%s", (unsigned long) count, one ? ", one with its sights" : "");
}

void web_logs_routes() {
    web_route("/api/times", send_times);
    web_route("/api/voyage", send_voyage);
}


// ************** The self tests

/*
 * The watch's rate: 2.5 s a day gaining from 12 s, over four days, fitted exactly; one sight an error and no rate;
 * two an hour apart a rate, under it none
 */
void test_watch_rate(self_test_t *test) {
    const double start = 2461400.5;
    double dates[5];
    double errors[5];

    for (int n = 0; n < 5; n++) {
        dates[n] = start + n * 0.9;
        errors[n] = 12.0 + 2.5 * n * 0.9;
    }

    const watch_rate_t fit = fit_watch_rate(dates, errors, 5);
    check_true(test, "watch rate: 2.5 s a day fitted", fit.rated && fabs(fit.secondsPerDay - 2.5) < 1e-6);
    check_true(test, "watch rate: the error at the last sight", fabs(fit.errorAtLast - (12.0 + 2.5 * 3.6)) < 1e-6);
    check_true(test, "watch rate: none left over", fit.rms < 1e-6 && fabs(fit.spanDays - 3.6) < 1e-9);

    const watch_rate_t single = fit_watch_rate(dates, errors, 1);
    check_true(test, "watch rate: one sight an error, no rate",
               !single.rated && single.points == 1 && fabs(single.errorAtLast - 12.0) < 1e-9);

    double close[2] = { start, start + 0.5 / 24 };
    const watch_rate_t near = fit_watch_rate(close, errors, 2);
    check_true(test, "watch rate: half an hour apart, no rate", !near.rated);

    close[1] = start + 2.0 / 24;
    const watch_rate_t apart = fit_watch_rate(close, errors, 2);
    check_true(test, "watch rate: two hours apart, a rate", apart.rated);

    const watch_rate_t none = fit_watch_rate(dates, errors, 0);
    check_true(test, "watch rate: no sights, nothing", !none.rated && none.points == 0);
}

// An answer captured as JSON; nullptr if it did not fit or does not parse
static cJSON *captured_json(void (*send)(), char *buffer, const size_t size) {
    web_capture(buffer, size);
    send();
    const bool fitted = web_capture_end();
    return fitted ? cJSON_Parse(buffer) : nullptr;
}

/*
 * /api/times and /api/voyage against the files they read: an entry for each line of the time log and each result of
 * the result log, in the history in use, as JSON
 */
void test_web_logs(self_test_t *test) {
    static constexpr size_t LOGS_JSON_SIZE = 24000;
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[LOGS_JSON_SIZE]);

    if (!check_true(test, "web logs: memory for the answers", buffer != nullptr)) {
        return;
    }

    const uint8_t place = result_log_history();
    ArchiveFile<TimeRecord> &timeLog = time_log_at(place);
    const bool timesThere = timeLog.setPlace(place) && file_exists(timeLog.path()) && timeLog.open(false);
    const uint32_t timeLines = timesThere ? timeLog.getCount() : 0;

    if (timesThere) {
        timeLog.close();
    }

    cJSON *times = captured_json(send_times, buffer.get(), LOGS_JSON_SIZE);
    const cJSON *entries = cJSON_GetObjectItem(times, "entries");
    check_true(test, "/api/times: JSON, an entry for each line of the time log",
               cJSON_IsArray(entries) && cJSON_GetArraySize(entries) == (int) timeLines);
    check_true(test, "/api/times: the rate's points no more than the entries",
               cJSON_GetObjectItem(cJSON_GetObjectItem(times, "rate"), "points") != nullptr &&
               cJSON_GetObjectItem(cJSON_GetObjectItem(times, "rate"), "points")->valueint <= (int) timeLines);
    cJSON_Delete(times);

    ResultLog &resultLog = resultLogs[place];
    const bool resultsThere = resultLog.exists() && resultLog.begin();
    const uint32_t results = resultsThere ? resultLog.results.getCount() : 0;

    if (resultsThere) {
        resultLog.end();
    }

    // Counted in the text, not parsed whole: a tree of every result's fields would take more heap than the self test
    // has beside the buffer. One result is parsed, the last
    web_capture(buffer.get(), LOGS_JSON_SIZE);
    send_voyage();
    const bool fitted = web_capture_end();
    const char *text = buffer.get();
    uint32_t counted = 0;

    for (const char *at = strstr(text, "{\"index\":"); fitted && at != nullptr; at = strstr(at + 1, "{\"index\":")) {
        counted++;
    }

    const size_t length = strlen(text);
    const bool framed = fitted && strncmp(text, "{\"place\":", 9) == 0 && length > 2 &&
                        strcmp(text + length - 2, "]}") == 0;
    check_true(test, "/api/voyage: a result for each of the result log, or too many to capture",
               (framed && counted == results) || (!fitted && results > 30));

    const char *last = strrchr(text, '{');
    char *end = last != nullptr ? strchr((char *) last, '}') : nullptr;

    if (fitted && results > 0 && end != nullptr) {
        end[1] = '\0';
        cJSON *result = cJSON_Parse(last);
        const cJSON *index = cJSON_GetObjectItem(result, "index");
        check_true(test, "/api/voyage: the last result JSON, its index the last",
                   cJSON_IsNumber(index) && index->valueint == (int) results - 1);
        cJSON_Delete(result);
    }

    test_note(test, "web logs: %lu time sights, %lu results, the voyage %u bytes, heap %u", (unsigned long) timeLines,
              (unsigned long) results, (unsigned) length, (unsigned) ESP.getFreeHeap());
}
