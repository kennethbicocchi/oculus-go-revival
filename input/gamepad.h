#pragma once

#include "pad.h"

// Input packet order, independent of Linux keycodes.
enum pad_button {
    SQUARE, CROSS, CIRCLE, TRIANGLE, L1, R1, L2, R2,
    SHARE, OPTIONS, L3, R3, PS, TOUCH, MUTE, BUTTON_COUNT
};
enum pad_axis {
    LEFT_X, LEFT_Y, RIGHT_X, RIGHT_Y, TRIGGER_L, TRIGGER_R, HAT_X, HAT_Y,
    QX, QY, QZ, QW, AXIS_COUNT
};

// Zero-initialize before first report. Quaternion maps controller axes to
// the user's neutral space (+X right, +Y up, -Z forward).
struct attitude {
    float q[4], bias[3], up[3], calibration_time;
    uint32_t ticks;
    bool initialized, held;
};

struct gamepad {
    int axis[AXIS_COUNT];
    unsigned buttons;
    int gyro[3], accel[3];
};

bool read_gamepad(enum model model, bool bluetooth, const uint8_t *packet, size_t size,
                  struct attitude *orientation, struct gamepad *gamepad);

size_t rumble_packet(enum model model, bool bluetooth, unsigned sequence,
                     uint8_t strong, uint8_t weak, uint8_t packet[BT_SIZE]);
