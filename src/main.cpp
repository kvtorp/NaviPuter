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

void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);

    WiFi.mode(WIFI_OFF);

    Serial.begin(115200);

    SPI.begin(SD_SPI_SCK_PIN, SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_CS_PIN);
    const bool cardMounted = SD.begin(SD_SPI_CS_PIN, SPI, 25000000, "/sd", 20, true);

    if (!cardMounted) {
        LOG_ERROR("ER0710", "Card failed, or not present");
    }
    LOG_STATUS("Starting init");
    setup_persistence();
    load_now();
    Positions.load();
    BodyIndex.initialise();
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
