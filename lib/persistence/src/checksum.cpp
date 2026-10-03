#include <Arduino.h>
#include "persistence.h"
//
// Created by kvtor on 25/09/2026.
//


void  UbxChecksum::reset() {
    checkA = 0;
    checkB = 0;
}

void UbxChecksum::update(const uint8_t *buffer, const size_t length) {
    for (size_t i = 0; i < length; i++) {
        update(buffer[i]);
    }
}

void UbxChecksum::update(const uint8_t b) {
    checkA = (checkA + b) & 0xff;
    checkB = (checkA + checkB) & 0xff;
}

bool UbxChecksum::check(const uint8_t verify_A, const uint8_t verify_B) const {
    return checkA == verify_A && checkB == verify_B;
}
