#pragma once

#include <Arduino.h>

enum ComponentId {
    Component_Turret,
    Component_Shoulder,
    Component_LittleNolan,
    Component_BigNolan,
    Component_I2cBus,
    Component_Multiplexer,
    Component_Count
};

enum ProfileId {
    Profile_TurretOnly,
    Profile_TurretAndShoulder,
    Profile_AllAngles,
    Profile_BigNolanOnly
};

enum {
    MT6701_COUNT = 3,
    AMT103_COUNT = 1
};

typedef struct {
    uint8_t sdaPin;
    uint8_t sclPin;
    uint32_t frequencyHz;
    uint16_t timeoutMs;
    uint8_t muxAddress;
} I2cWiring;

typedef struct {
    ComponentId id;
    const char* name;
    uint8_t muxChannel;
    uint8_t address;
    int8_t directionSign;
    double zeroOffsetDegrees;
} Mt6701Setup;

typedef struct {
    ComponentId id;
    const char* name;
    uint8_t pinA;
    uint8_t pinB;
    int32_t pulsesPerRevolution;
    int8_t directionSign;
} Amt103Setup;

typedef struct {
    const char* name;
    bool enabled[Component_Count];
} ProfileSelection;

extern const I2cWiring i2cWiring;
extern const Mt6701Setup mt6701Setup[MT6701_COUNT];
extern const Amt103Setup amt103Setup[AMT103_COUNT];

ProfileSelection getProfileSelection(ProfileId profile);
