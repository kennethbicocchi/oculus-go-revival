#include "gamepad.h"

#include <math.h>
#include <string.h>

static int16_t unpack(const uint8_t *p) {
    return (int16_t)(p[0] | (uint16_t)p[1] << 8);
}

static float norm2(const float v[3]) {
    return v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
}

// Integrate body-frame angular velocity and correct tilt using gravity.
// No magnetometer or position measurement. Recenter manually to reset yaw.
static void update(struct attitude *s, enum model model, uint32_t ticks, struct gamepad *g) {
    float omega[3], a[3];
    for (int i = 0; i < 3; ++i) {
        omega[i] = g->gyro[i] * (3.14159265f / (16 * 180));
        a[i] = g->accel[i] / 8192.0f;
    }
    // Sony sensor clocks are 187.5 kHz (DS4) and 3 MHz (DualSense).
    // Use unsigned subtraction for wraparound, not Bluetooth arrival times.
    uint32_t delta = ticks - s->ticks;
    float dt = model == DS4 ? (uint16_t)delta / 187500.0f : delta / 3000000.0f;
    bool held = (g->buttons & (1u << TOUCH)) != 0;
    if (!s->initialized || (held && !s->held)) {
        *s = (struct attitude){.q = {0, 0, 0, 1}, .initialized = true};
        dt = 0;
    }
    s->held = held;
    s->ticks = ticks;
    if (dt > 0.05f) dt = 0;

    float *q = s->q;
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float m = sqrtf(norm2(a));
    bool gravity = m > 0.88f && m < 1.12f;
    // Brief stillness at startup or after recentering estimates gyro bias.
    if (gravity && dt > 0 && s->calibration_time < 0.6f && norm2(omega) < 0.0012f) {
        s->calibration_time += dt;
        for (int i = 0; i < 3; ++i)
            s->bias[i] += (omega[i] - s->bias[i]) * dt / s->calibration_time;
    }
    for (int i = 0; i < 3; ++i) omega[i] -= s->bias[i];
    if (gravity) {
        for (int i = 0; i < 3; ++i) a[i] /= m;
        // Transform initial up into today's controller frame via inverse(q).
        float *u = s->up;
        if (norm2(u) == 0) memcpy(u, a, sizeof s->up);
        float ux = (1-2*(y*y+z*z))*u[0] + 2*(x*y+z*w)*u[1] + 2*(x*z-y*w)*u[2];
        float uy = 2*(x*y-z*w)*u[0] + (1-2*(x*x+z*z))*u[1] + 2*(y*z+x*w)*u[2];
        float uz = 2*(x*z+y*w)*u[0] + 2*(y*z-x*w)*u[1] + (1-2*(x*x+y*y))*u[2];
        omega[0] += 1.5f * (a[1]*uz - a[2]*uy);
        omega[1] += 1.5f * (a[2]*ux - a[0]*uz);
        omega[2] += 1.5f * (a[0]*uy - a[1]*ux);
    }
    float dx = omega[0] * dt/2, dy = omega[1] * dt/2, dz = omega[2] * dt/2;
    q[0] += w*dx + y*dz - z*dy;
    q[1] += w*dy + z*dx - x*dz;
    q[2] += w*dz + x*dy - y*dx;
    q[3] -= x*dx + y*dy + z*dz;
    float scale = 1.0f / sqrtf(norm2(q) + q[3]*q[3]);
    for (int i = 0; i < 4; ++i) {
        q[i] *= scale;
        g->axis[QX+i] = (int)lroundf(q[i] * 32767);
    }
}

bool read_gamepad(enum model model, bool bluetooth, const uint8_t *packet, size_t size,
                  struct attitude *s, struct gamepad *g) {
    struct sample touch;
    if (!decode(model, bluetooth, packet, size, &touch)) return false;
    const uint8_t *base = packet + (bluetooth ? (model == DS4 ? 3 : 2) : 1);
    const uint8_t *buttons = base + (model == DS4 ? 4 : 7);
    const uint8_t *triggers = base + (model == DS4 ? 7 : 4);
    const uint8_t *gyro = base + (model == DS4 ? 12 : 15);
    const uint8_t *time = base + (model == DS4 ? 9 : 27);
    unsigned hat = buttons[0] & 15;
    static const int hat_x[] = {0, 1, 1, 1, 0, -1, -1, -1, 0};
    static const int hat_y[] = {-1, -1, 0, 1, 1, 1, 0, -1, 0};
    if (hat > 8) return false;
    g->buttons = (buttons[0] >> 4) | (buttons[1] << 4)
               | ((buttons[2] & (model == DS4 ? 3 : 7)) << 12);
    // Both 127 and 128 map to zero. The reported extrema are symmetric.
    for (int i = 0; i < 4; ++i) g->axis[i] = base[i] - (base[i] < 128 ? 127 : 128);
    g->axis[TRIGGER_L] = triggers[0];
    g->axis[TRIGGER_R] = triggers[1];
    g->axis[HAT_X] = hat_x[hat];
    g->axis[HAT_Y] = hat_y[hat];
    for (int i = 0; i < 3; ++i) {
        g->gyro[i] = unpack(gyro + 2*i);
        g->accel[i] = unpack(gyro + 6 + 2*i);
    }
    uint32_t ticks = (uint16_t)unpack(time);
    if (model == DUALSENSE) ticks |= (uint32_t)(uint16_t)unpack(time + 2) << 16;
    update(s, model, ticks, g);
    return true;
}
