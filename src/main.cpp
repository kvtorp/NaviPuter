#include <Arduino.h>

#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include <M5GFX.h>
#include <FFat.h>
#include <screen.h>
#include <menus.h>
#include <positions.h>

#include <persistence.h>

#include <stars_calc.h>
#include <index.h>

#include "stars_persistence.h"

#define SD_SPI_SCK_PIN 40
#define SD_SPI_MISO_PIN 39
#define SD_SPI_MOSI_PIN 14
#define SD_SPI_CS_PIN 12

M5Canvas canvas(&M5Cardputer.Display);

#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

void buildBodyCatalog() {
    int starCatalogue = open(ASTRO_STAR_CATALOGUE, O_RDONLY);

    unsigned long start = micros();
    BodyIndex.openFile(true);

    if (BodyIndex.getState() != RecordState::Synced) {
        close(starCatalogue);
        LOG_ERROR("ER0701", "Body index could not be opened for writing");
        return;
    }

    StarCatalogueHeader catalogueHeader = StarCatalogueHeader();
    StarCatalogueRecord catalogueRecord = StarCatalogueRecord();

    catalogueHeader.setFileDescriptor(starCatalogue);
    catalogueRecord.setFileDescriptor(starCatalogue);

    if (starCatalogue < 0) {
        LOG_ERROR("ER0702", "No star catalogue");
        return;
    }

    catalogueHeader.read();

    if (catalogueHeader.getState() != RecordState::Synced) {
        close(starCatalogue);
        LOG_ERROR("ER0703", "Star catalogue header could not be read");
        return;
    }

    if (catalogueHeader.getFileType() != FILE_TYPE_STAR_CATALOGUE) {
        close(starCatalogue);
        LOG_ERROR("ER0704", "Star catalogue file is not a star catalogue");
        return;
    }

    int numberOfStars = catalogueHeader.getNumStars();

    for (int i = 0; i < numberOfStars; i++) {
        catalogueRecord.reset();
        catalogueRecord.readNext();
        if (catalogueRecord.getState() != RecordState::Synced) {
            LOG_ERROR("ER0705", "Star catalogue record %d could not be read", i);
            continue;
        }

        BodyIndex.add(catalogueRecord.getStarName(), STAR(catalogueRecord.getStarIndex()));
    }

    int solarCatalogue = open(ASTRO_SOLAR_SYSTEM_CATALOGUE, O_RDONLY);

    if (solarCatalogue < 0) {
        LOG_ERROR("ER0706", "No solar system catalogue");
        return;
    }

    SolarCatalogHeader solarHeader = SolarCatalogHeader();
    SolarCatalogBody solarBody = SolarCatalogBody();

    solarHeader.setFileDescriptor(solarCatalogue);
    solarBody.setFileDescriptor(solarCatalogue);

    solarHeader.read();

    if (solarHeader.getState() != RecordState::Synced) {
        close(solarCatalogue);
        LOG_ERROR("ER0707", "Solar catalogue header could not be read");
        return;
    }

    if (solarHeader.getFileType() != FILE_TYPE_SOLAR_CATALOGUE) {
        close(solarCatalogue);
        LOG_ERROR("ER0708", "Solar catalogue file is not a solar catalogue");
        return;
    }

    int numberOfBodies = solarHeader.getNumObjects();

    for (int i = 0; i < numberOfBodies; i++) {
        solarBody.reset();
        solarBody.readNext();

        if (solarBody.getState() != RecordState::Synced) {
            LOG_ERROR("ER0709", "Solar catalogue record %d could not be read", i);
            continue;
        }

        if (solarBody.getUsed() == 0) {
            continue;
        }

        BodyIndex.add(solarBody.getName(), SOLAR(solarBody.getBodyIndex()));
    }

    BodyIndex.closeFile();

    unsigned long end = micros();

    LOG_STATUS("Body index rebuilt in %lu us", end - start);
}

void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);

    WiFi.mode(WIFI_OFF);

    Serial.begin(115200);

    SPI.begin(SD_SPI_SCK_PIN, SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_CS_PIN);
    delay(3000);
    if (!SD.begin(SD_SPI_CS_PIN, SPI, 25000000, "/sd", 20, true)) {
        LOG_ERROR("ER0710", "Card failed, or not present");
    }
    LOG_STATUS("Starting init");
    setup_persistence();
    load_now();
    Positions.load();
    BodyIndex.initialise();
    if (BodyIndex.isEmpty()) {
        LOG_STATUS("Body index is empty, trying to regenerate");
        buildBodyCatalog();
        BodyIndex.initialise();
    }
    screen.init(&canvas);
    KeyboardListener* root = getRootMenu();
    keys.setRootListener(root);
    root->display();
    LOG_STATUS("Init done");
}

void loop() {
    M5Cardputer.update();
    keys.update();
}
