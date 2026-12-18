#pragma once
#include <array>
#include <cstddef>

#ifndef ARDUINO_ADAFRUIT_FEATHER_ESP32S3
#error "TikDo requires Adafruit Feather ESP32-S3."
#endif
// Adafruit 5477: A0..A5, separate setup input at pad 12.
constexpr std::array<int, 6> kButtonPins = {{18, 17, 16, 15, 14, 8}};
constexpr int kSetupPin = 12;
constexpr bool validFeatherInputs() {
    constexpr int reserved[] = {0, 3, 4, 5, 6, 7, 9, 10, 11, 13, 19, 20, 21, 35, 36};
    for (std::size_t i = 0; i < kButtonPins.size(); ++i) {
        const int pin = kButtonPins[i];
        if (pin < 0 || pin > 21 || pin == kSetupPin) return false;
        for (int used : reserved) if (pin == used || kSetupPin == used) return false;
        for (std::size_t j = 0; j < i; ++j) if (pin == kButtonPins[j]) return false;
    }
    return kSetupPin >= 0 && kSetupPin <= 21;
}
static_assert(validFeatherInputs(), "Feather button GPIO collision or non-RTC pin");
