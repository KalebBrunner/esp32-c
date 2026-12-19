#include <Arduino.h>
#include <esp_timer.h>
#include <math.h>
#include "amt103.h"
#include "mt6701.h"
#include "tca9548a.h"
#include "board_pins.h"

typedef struct {
    MT6701 encoder;
    uint8_t muxChannel;
} Mt6701Input;

typedef struct {
    Mt6701Input turret;
    Mt6701Input shoulder;
    Mt6701Input littleNolan;
    AMT103 bigNolan;
    uint8_t muxAddress;
    int64_t startUs;
    int64_t screenRefreshUs;
    int64_t nextScreenRefreshUs;
    uint32_t rowsPerHeader;
    uint32_t displayedRows;
    uint32_t idleDelayMs;
} Application;

Application applicationState = {};

double captureInputAngle(const Mt6701Input* input, uint8_t muxAddress) {
    if (!tca9548aSelectChannel(input->encoder.config.bus, muxAddress, input->muxChannel)) {
        return NAN;
    }
    return captureMt6701Angle(&input->encoder);
}

void printScreen(int64_t elapsedUs, double turretAngle, bool showHeader) {
    const int64_t microsecondsPerMillisecond = 1000;
    const uint64_t millisecondsPerSecond = 1000;
    uint64_t elapsedMs = elapsedUs / microsecondsPerMillisecond;
    if (showHeader) {
        Serial.println("   Time (s) | Turret (deg)");
    }
    Serial.printf("%8llu.%03u | ",
                  (unsigned long long)(elapsedMs / millisecondsPerSecond),
                  (unsigned)(elapsedMs % millisecondsPerSecond));
    if (isfinite(turretAngle)) {
        Serial.printf("%12.2f\n", turretAngle);
    } else {
        Serial.println("          --");
    }
}

void setup() {
    Serial.begin(115200);
    delay(1000);

    Application* app = &applicationState;
    app->muxAddress = 0x70;
    app->screenRefreshUs = 100000;
    app->rowsPerHeader = 30;
    app->idleDelayMs = 1;

    const uint32_t busFrequencyHz = 100000;
    const uint16_t busTimeoutMs = 5;
    Wire.begin(Pin_SDA, Pin_SCL, busFrequencyHz);
    Wire.setTimeOut(busTimeoutMs);

    app->turret.muxChannel = 0;
    app->turret.encoder.config = {
        .bus = &Wire,
        .address = 0x06,
        .directionSign = 1,
        .zeroOffsetDegrees = 0.0
    };

    app->shoulder.muxChannel = 1;
    app->shoulder.encoder.config = {
        .bus = &Wire,
        .address = 0x06,
        .directionSign = 1,
        .zeroOffsetDegrees = 0.0
    };

    app->littleNolan.muxChannel = 2;
    app->littleNolan.encoder.config = {
        .bus = &Wire,
        .address = 0x06,
        .directionSign = 1,
        .zeroOffsetDegrees = 0.0
    };

    app->bigNolan.config = {
        .pinA = 5,
        .pinB = 4,
        .pulsesPerRevolution = 2048,
        .directionSign = 1
    };
    // amt103Start(&app->bigNolan);

    Serial.printf("I2C: SDA=%u SCL=%u | mux=0x%02X | turret channel=%u address=0x%02X\n",
                  (unsigned)Pin_SDA, (unsigned)Pin_SCL, (unsigned)app->muxAddress,
                  (unsigned)app->turret.muxChannel, (unsigned)app->turret.encoder.config.address);
    app->startUs = esp_timer_get_time();
    app->nextScreenRefreshUs = app->startUs;
}

void loop() {
    Application* app = &applicationState;

    // Measure inputs.
    double turretAngle = captureInputAngle(&app->turret, app->muxAddress);
    // double shoulderAngle = captureInputAngle(&app->shoulder, app->muxAddress);
    // double littleNolanAngle = captureInputAngle(&app->littleNolan, app->muxAddress);
    // double bigNolanAngle = captureAmt103Angle(&app->bigNolan);

    // Calculate desired outputs from the measurements here.

    // Write outputs. Future motor commands belong here, independently of printing.

    int64_t nowUs = esp_timer_get_time();
    if (nowUs >= app->nextScreenRefreshUs) {
        bool showHeader = app->displayedRows++ % app->rowsPerHeader == 0;
        printScreen(nowUs - app->startUs, turretAngle, showHeader);
        app->nextScreenRefreshUs = nowUs + app->screenRefreshUs;
    }

    delay(app->idleDelayMs);
}
