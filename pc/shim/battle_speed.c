#include "battle_speed.h"

static int speedMode = BATTLE_SPEED_NORMAL;

int battleSpeedStep(int mode, int gate, int baseStep) {
    if (!gate) {
        return baseStep;
    }
    switch (mode) {
    case BATTLE_SPEED_X15:
        return baseStep + baseStep / 2;
    case BATTLE_SPEED_X2:
        return baseStep * 2;
    case BATTLE_SPEED_X3:
        return baseStep * 3;
    default:
        return baseStep;
    }
}

int battleSpeedHeldStep(int mode, int gate, int held, int baseStep) {
    if (gate && held) {
        return baseStep * BATTLE_SPEED_HOLD_FACTOR;
    }
    return battleSpeedStep(mode, gate, baseStep);
}

void battleSpeedSetMode(int mode) {
    speedMode = (mode >= 0 && mode < BATTLE_SPEED_MODES) ? mode : BATTLE_SPEED_NORMAL;
}

int battleSpeedMode(void) {
    return speedMode;
}

int battleSpeedChoose(int setting, int preview) {
    return preview >= 0 && preview < BATTLE_SPEED_MODES ? preview : setting;
}
