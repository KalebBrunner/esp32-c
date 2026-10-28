#include "profiles.h"
#include "board_pins.h"

const I2cWiring i2cWiring = {
    .sdaPin = Pin_SDA,
    .sclPin = Pin_SCL,
    .frequencyHz = 100000,
    .timeoutMs = 5,
    .muxAddress = 0x70
};

const Mt6701Setup mt6701Setup[MT6701_COUNT] = {
    {
        .id = Component_Turret,
        .name = "Turret",
        .muxChannel = 0,
        .address = 0x06,
        .directionSign = 1,
        .zeroOffsetDegrees = 0.0
    },
    {
        .id = Component_Shoulder,
        .name = "Shoulder",
        .muxChannel = 1,
        .address = 0x06,
        .directionSign = 1,
        .zeroOffsetDegrees = 0.0
    },
    {
        .id = Component_LittleNolan,
        .name = "Little Nolan",
        .muxChannel = 2,
        .address = 0x06,
        .directionSign = 1,
        .zeroOffsetDegrees = 0.0
    }
};

const Amt103Setup amt103Setup[AMT103_COUNT] = {
    {
        .id = Component_BigNolan,
        .name = "Big Nolan",
        .pinA = 5,
        .pinB = 4,
        .pulsesPerRevolution = 2048,
        .directionSign = 1
    }
};

ProfileSelection getProfileSelection(ProfileId profile) {
    ProfileSelection selection = {};
    switch (profile) {
        case Profile_TurretOnly:
            selection.name = "Turret only";
            selection.enabled[Component_Turret] = true;
            selection.enabled[Component_I2cBus] = true;
            selection.enabled[Component_Multiplexer] = true;
            break;
        case Profile_TurretAndShoulder:
            selection.name = "Turret and shoulder";
            selection.enabled[Component_Turret] = true;
            selection.enabled[Component_Shoulder] = true;
            selection.enabled[Component_I2cBus] = true;
            selection.enabled[Component_Multiplexer] = true;
            break;
        case Profile_AllAngles:
            selection.name = "All angles";
            selection.enabled[Component_Turret] = true;
            selection.enabled[Component_Shoulder] = true;
            selection.enabled[Component_LittleNolan] = true;
            selection.enabled[Component_BigNolan] = true;
            selection.enabled[Component_I2cBus] = true;
            selection.enabled[Component_Multiplexer] = true;
            break;
        case Profile_BigNolanOnly:
            selection.name = "Big Nolan only";
            selection.enabled[Component_BigNolan] = true;
            break;
    }
    return selection;
}
