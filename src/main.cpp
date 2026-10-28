#include <Arduino.h>
#include <esp_timer.h>
#include <math.h>
#include "amt103.h"
#include "mt6701.h"
#include "tca9548a.h"
#include "profiles.h"

const ProfileId selectedProfile = Profile_TurretOnly;

typedef struct {
    const Mt6701Setup* setup;
    MT6701* device;
} ActiveMt6701;

typedef struct {
    const Amt103Setup* setup;
    AMT103* device;
} ActiveAmt103;

typedef struct {
    ActiveMt6701 mt6701s[MT6701_COUNT];
    size_t mt6701Count;
    ActiveAmt103 amt103s[AMT103_COUNT];
    size_t amt103Count;
} ActiveDevices;

typedef struct {
    bool started;
    bool sampleAvailable;
    int64_t lastSuccessUs;
} ComponentStatus;

typedef struct {
    MT6701 mt6701s[MT6701_COUNT];
    AMT103 amt103s[AMT103_COUNT];
    ProfileSelection profile;
    ActiveDevices active;
    ComponentStatus status[Component_Count];
    bool running;
    int64_t screenRefreshUs;
    uint32_t rowsPerHeader;
    uint32_t idleDelayMs;
    int64_t startUs;
    int64_t nextScreenRefreshUs;
    uint32_t displayedRows;
} Application;

Application applicationState = {};

static bool availableGpio(uint8_t pin) {
    return pin > 0 && pin <= 21 && pin != 3 && pin != 19 && pin != 20;
}

const char* validateInventory(void) {
    if (!availableGpio(i2cWiring.sdaPin) || !availableGpio(i2cWiring.sclPin) ||
        i2cWiring.sdaPin == i2cWiring.sclPin) {
        return "I2C pins overlap or use a reserved/unsupported GPIO.";
    }
    if (i2cWiring.frequencyHz == 0 || i2cWiring.frequencyHz > 400000 ||
        i2cWiring.timeoutMs == 0 || i2cWiring.muxAddress < 0x70 || i2cWiring.muxAddress > 0x77) {
        return "Invalid I2C bus or multiplexer settings.";
    }

    bool assignedIds[Component_Count] = {};
    for (size_t i = 0; i < MT6701_COUNT; ++i) {
        const Mt6701Setup* sensor = &mt6701Setup[i];
        if (sensor->id < 0 || sensor->id >= Component_I2cBus || assignedIds[sensor->id]) {
            return "Duplicate or invalid sensor ID.";
        }
        assignedIds[sensor->id] = true;
        if (sensor->name == NULL || sensor->muxChannel >= 8 ||
            (sensor->address != 0x06 && sensor->address != 0x46) ||
            (sensor->directionSign != 1 && sensor->directionSign != -1) ||
            !isfinite(sensor->zeroOffsetDegrees)) {
            return "Invalid MT6701 configuration.";
        }
        for (size_t j = 0; j < i; ++j) {
            if (sensor->muxChannel == mt6701Setup[j].muxChannel &&
                sensor->address == mt6701Setup[j].address) {
                return "Two MT6701s share an address on the same mux channel.";
            }
        }
    }

    for (size_t i = 0; i < AMT103_COUNT; ++i) {
        const Amt103Setup* sensor = &amt103Setup[i];
        if (sensor->id < 0 || sensor->id >= Component_I2cBus || assignedIds[sensor->id]) {
            return "Duplicate or invalid sensor ID.";
        }
        assignedIds[sensor->id] = true;
        if (sensor->name == NULL || !availableGpio(sensor->pinA) || !availableGpio(sensor->pinB) ||
            sensor->pinA == sensor->pinB || sensor->pulsesPerRevolution <= 0 ||
            (sensor->directionSign != 1 && sensor->directionSign != -1)) {
            return "Invalid AMT103 configuration.";
        }
        if (sensor->pinA == i2cWiring.sdaPin || sensor->pinA == i2cWiring.sclPin ||
            sensor->pinB == i2cWiring.sdaPin || sensor->pinB == i2cWiring.sclPin) {
            return "AMT103 pins overlap the shared I2C pins.";
        }
        for (size_t j = 0; j < i; ++j) {
            if (sensor->pinA == amt103Setup[j].pinA || sensor->pinA == amt103Setup[j].pinB ||
                sensor->pinB == amt103Setup[j].pinA || sensor->pinB == amt103Setup[j].pinB) {
                return "Two AMT103s share a GPIO.";
            }
        }
    }
    for (int id = Component_Turret; id < Component_I2cBus; ++id) {
        if (!assignedIds[id]) {
            return "A sensor ID has no inventory entry.";
        }
    }
    return NULL;
}

const char* validateProfile(const ProfileSelection* profile) {
    if (profile->name == NULL) {
        return "Unknown profile.";
    }
    if (profile->enabled[Component_Multiplexer] && !profile->enabled[Component_I2cBus]) {
        return "Multiplexer requires the I2C bus.";
    }
    for (size_t i = 0; i < MT6701_COUNT; ++i) {
        if (profile->enabled[mt6701Setup[i].id] &&
            (!profile->enabled[Component_I2cBus] || !profile->enabled[Component_Multiplexer])) {
            return "An MT6701 requires both the I2C bus and multiplexer.";
        }
    }
    return NULL;
}

void buildActivePlan(Application* app) {
    app->active = {};
    for (size_t i = 0; i < MT6701_COUNT; ++i) {
        if (app->profile.enabled[mt6701Setup[i].id]) {
            ActiveMt6701 entry = {&mt6701Setup[i], &app->mt6701s[i]};
            app->active.mt6701s[app->active.mt6701Count++] = entry;
        }
    }
    for (size_t i = 0; i < AMT103_COUNT; ++i) {
        if (app->profile.enabled[amt103Setup[i].id]) {
            ActiveAmt103 entry = {&amt103Setup[i], &app->amt103s[i]};
            app->active.amt103s[app->active.amt103Count++] = entry;
        }
    }
}

bool startActiveDevices(Application* app) {
    if (app->profile.enabled[Component_I2cBus]) {
        if (!Wire.begin(i2cWiring.sdaPin, i2cWiring.sclPin, i2cWiring.frequencyHz)) {
            Serial.println("I2C startup failed.");
            return false;
        }
        Wire.setTimeOut(i2cWiring.timeoutMs);
        app->status[Component_I2cBus].started = true;
    }
    if (app->profile.enabled[Component_Multiplexer]) {
        Wire.beginTransmission(i2cWiring.muxAddress);
        if (Wire.endTransmission() != 0) {
            Serial.println("Multiplexer did not respond.");
            return false;
        }
        app->status[Component_Multiplexer].started = true;
    }
    for (size_t i = 0; i < app->active.mt6701Count; ++i) {
        ActiveMt6701* entry = &app->active.mt6701s[i];
        entry->device->config = {
            .bus = &Wire,
            .address = entry->setup->address,
            .directionSign = entry->setup->directionSign,
            .zeroOffsetDegrees = entry->setup->zeroOffsetDegrees
        };
        app->status[entry->setup->id].started = true;
    }
    for (size_t i = 0; i < app->active.amt103Count; ++i) {
        ActiveAmt103* entry = &app->active.amt103s[i];
        entry->device->config = {
            .pinA = entry->setup->pinA,
            .pinB = entry->setup->pinB,
            .pulsesPerRevolution = entry->setup->pulsesPerRevolution,
            .directionSign = entry->setup->directionSign
        };
        amt103Start(entry->device);
        app->status[entry->setup->id].started = true;
    }
    return true;
}

void captureAngles(Application* app, double angles[Component_Count]) {
    for (size_t i = 0; i < Component_Count; ++i) {
        angles[i] = NAN;
    }
    for (size_t i = 0; i < app->active.mt6701Count; ++i) {
        const ActiveMt6701* entry = &app->active.mt6701s[i];
        if (tca9548aSelectChannel(&Wire, i2cWiring.muxAddress, entry->setup->muxChannel)) {
            angles[entry->setup->id] = captureMt6701Angle(entry->device);
        }
    }
    for (size_t i = 0; i < app->active.amt103Count; ++i) {
        const ActiveAmt103* entry = &app->active.amt103s[i];
        angles[entry->setup->id] = captureAmt103Angle(entry->device);
    }
    int64_t nowUs = esp_timer_get_time();
    for (int id = Component_Turret; id < Component_I2cBus; ++id) {
        app->status[id].sampleAvailable = isfinite(angles[id]);
        if (app->status[id].sampleAvailable) {
            app->status[id].lastSuccessUs = nowUs;
        }
    }
}

static void printAngle(double angle) {
    if (isfinite(angle)) {
        Serial.printf(" | %16.2f", angle);
    } else {
        Serial.printf(" | %16s", "--");
    }
}

void printScreen(const ActiveDevices* active, const double angles[Component_Count],
                 int64_t elapsedUs, bool showHeader) {
    const int64_t microsecondsPerMillisecond = 1000;
    const uint64_t millisecondsPerSecond = 1000;
    if (showHeader) {
        Serial.print("   Time (s)");
        for (size_t i = 0; i < active->mt6701Count; ++i) {
            Serial.printf(" | %16s", active->mt6701s[i].setup->name);
        }
        for (size_t i = 0; i < active->amt103Count; ++i) {
            Serial.printf(" | %16s", active->amt103s[i].setup->name);
        }
        Serial.println("  (degrees)");
    }
    uint64_t elapsedMs = elapsedUs / microsecondsPerMillisecond;
    Serial.printf("%8llu.%03u", (unsigned long long)(elapsedMs / millisecondsPerSecond),
                  (unsigned)(elapsedMs % millisecondsPerSecond));
    for (size_t i = 0; i < active->mt6701Count; ++i) {
        printAngle(angles[active->mt6701s[i].setup->id]);
    }
    for (size_t i = 0; i < active->amt103Count; ++i) {
        printAngle(angles[active->amt103s[i].setup->id]);
    }
    Serial.println();
}

void setup() {
    Serial.begin(115200);
    delay(1000);
    Application* app = &applicationState;
    app->screenRefreshUs = 100000;
    app->rowsPerHeader = 30;
    app->idleDelayMs = 1;
    app->profile = getProfileSelection(selectedProfile);

    const char* error = validateInventory();
    if (error == NULL) {
        error = validateProfile(&app->profile);
    }
    if (error != NULL) {
        Serial.printf("Configuration rejected: %s\n", error);
        return;
    }
    buildActivePlan(app);
    Serial.printf("Profile: %s | MT6701: %u | AMT103: %u\n", app->profile.name,
                  (unsigned)app->active.mt6701Count, (unsigned)app->active.amt103Count);
    if (!startActiveDevices(app)) {
        return;
    }
    app->startUs = esp_timer_get_time();
    app->nextScreenRefreshUs = app->startUs;
    app->running = true;
}

void loop() {
    Application* app = &applicationState;
    if (!app->running) {
        delay(app->idleDelayMs);
        return;
    }
    int64_t nowUs = esp_timer_get_time();
    if (nowUs < app->nextScreenRefreshUs) {
        delay(app->idleDelayMs);
        return;
    }

    double angles[Component_Count];
    captureAngles(app, angles);
    nowUs = esp_timer_get_time();
    bool showHeader = app->displayedRows++ % app->rowsPerHeader == 0;
    printScreen(&app->active, angles, nowUs - app->startUs, showHeader);
    app->nextScreenRefreshUs = nowUs + app->screenRefreshUs;
}
