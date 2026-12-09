#include <assert.h>
#include <stdio.h>
#include "../source/lindberghrecomp/src/runtime/mouse_shake.h"

int main(void)
{
    MouseShake s;
    mouse_shake_reset(&s);
    /* Aiming in one direction, including a long sweep, never struggles. */
    for (unsigned t = 10; t < 500; t += 10) mouse_shake_motion(&s, 40, 0, t);
    assert(!mouse_shake_pulse(&s, 500));
    /* Small alternating hand jitter must not count as a deliberate shake. */
    mouse_shake_reset(&s);
    for (unsigned t = 10; t < 500; t += 10) mouse_shake_motion(&s, t % 20 ? 2 : -2, 0, t);
    assert(!mouse_shake_pulse(&s, 500));
    for (int axis = 0; axis < 2; axis++) {
        mouse_shake_reset(&s);
        mouse_shake_motion(&s, axis ? 0 : 28, axis ? 28 : 0, 100);
        mouse_shake_motion(&s, axis ? 0 : -28, axis ? -28 : 0, 150);
        assert(!mouse_shake_pulse(&s, 150));
        mouse_shake_motion(&s, axis ? 0 : 28, axis ? 28 : 0, 200);
        assert(mouse_shake_pulse(&s, 200));
        assert(mouse_shake_pulse(&s, 239));
        assert(!mouse_shake_pulse(&s, 240));
        /* Very rapid turns cannot spam new pulses. */
        mouse_shake_motion(&s, axis ? 0 : -28, axis ? -28 : 0, 220);
        assert(s.pulses == 1);
        mouse_shake_motion(&s, axis ? 0 : 28, axis ? 28 : 0, 300);
        assert(s.pulses == 2 && mouse_shake_pulse(&s, 300));
        /* Leaving a grab, pausing or losing focus resets residual motion. */
        mouse_shake_reset(&s);
        assert(!mouse_shake_pulse(&s, 301));
    }
    mouse_shake_reset(&s);
    mouse_shake_motion(&s, 28, 0, 100);
    mouse_shake_motion(&s, -28, 0, 150);
    mouse_shake_motion(&s, 28, 0, 700);
    assert(!mouse_shake_pulse(&s, 700));
    /* SDL's millisecond clock wraps; an active pulse still expires. */
    mouse_shake_reset(&s);
    mouse_shake_motion(&s, 28, 0, UINT32_MAX - 100);
    mouse_shake_motion(&s, -28, 0, UINT32_MAX - 50);
    mouse_shake_motion(&s, 28, 0, UINT32_MAX - 10);
    assert(mouse_shake_pulse(&s, 5));
    assert(!mouse_shake_pulse(&s, 30));
    LightgunShake gun[2];
    lightgun_shake_reset(&gun[0]);
    lightgun_shake_reset(&gun[1]);
    const int horizontal[] = {300, 385, 300, 385};
    for (unsigned i = 0; i < 4; ++i)
        lightgun_shake_sample(&gun[0], horizontal[i], 250, 960, 540, 20 * i);
    assert(mouse_shake_pulse(&gun[0].motion, 60));
    assert(!mouse_shake_pulse(&gun[1].motion, 60));
    lightgun_shake_sample(&gun[0], -1, 250, 960, 540, 61);
    assert(!mouse_shake_pulse(&gun[0].motion, 61));
    for (unsigned i = 0; i < 4; ++i)
        lightgun_shake_sample(&gun[1], 1200, horizontal[i] * 4, 3840, 2160, 100 + 20 * i);
    assert(mouse_shake_pulse(&gun[1].motion, 160));
    lightgun_shake_reset(&gun[1]);
    for (unsigned i = 0; i < 6; ++i)
        lightgun_shake_sample(&gun[1], 300 + 350 * (i % 2), 250, 960, 540, 20 * i);
    assert(!mouse_shake_pulse(&gun[1].motion, 100));
    lightgun_shake_reset(&gun[1]);
    for (unsigned i = 0; i < 4; ++i)
        lightgun_shake_sample(&gun[1], horizontal[i], 250, 960, 540, 150 * i);
    assert(!mouse_shake_pulse(&gun[1].motion, 450));
    lightgun_shake_reset(&gun[1]);
    for (unsigned i = 0; i < 40; ++i)
        lightgun_shake_sample(&gun[1], 300 + 3 * (i % 2), 250, 960, 540, 20 * i);
    assert(!mouse_shake_pulse(&gun[1].motion, 780));
    puts("Mouse shake: deliberate horizontal/vertical gestures, jitter, sweeps, timing, resets and clock wrap passed.");
    return 0;
}
