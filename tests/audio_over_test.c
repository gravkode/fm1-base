/* SPDX-License-Identifier: MPL-2.0 */
/* audio_over (device/audio_over.c): when the app must shed, over simulated renders. Built twice: a block ahead
 * (FM1B_AUDIO_AHEAD) and not. Not the chip: the interrupt's order (main_fm1.c fm1_alnk0_irq) is played here. */
#include <stdio.h>
#include <stdint.h>

#define HALF_FRAMES 256u
#include "audio_over.c"

#define BLOCK (HALF_FRAMES * 544u)
#define BUDGET 5802u
static int fails;
static void want(const char *what, int ok)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    fails += !ok;
}

static uint32_t load_q12, now, due, over, lost;     /* due: the next half's time; lost: a block not ready for its half */
static void start(uint32_t load_pct)
{
    now = due = 0xFFFF0000u;                        /* (the ticks wrap on the way) */
    load_q12 = load_pct * 4096u / 100u;
    over = lost = 0;
#if FM1B_AUDIO_AHEAD
    audio_owed = audio_over_rest = 0;
#endif
}
static uint32_t render(uint32_t pct)                /* one block of pct of its time -> whether to shed */
{
    const uint32_t us = BUDGET * pct / 100u;
    uint32_t o, ok;
    if ((int32_t)(due - now) > 0)
        now = due;                                  /* (waits for its half) */
    ok = !FM1B_AUDIO_AHEAD || now - due < BLOCK;    /* (ahead: the last one copied in, unless the next half is due too) */
#if FM1B_AUDIO_AHEAD
    audio_over_begin(now);
#endif
    now += BLOCK / 100u * pct;
    load_q12 = (load_q12 * 15u + us * 4096u / BUDGET + 8u) / 16u;
    o = audio_over(now, us, BUDGET, load_q12);
    over += o;
    lost += FM1B_AUDIO_AHEAD ? !ok : now - due >= BLOCK;
    due += BLOCK;
    if (!ok && (int32_t)(now - due) >= 0)
        due += BLOCK;                               /* (a half missed: the next dropped) */
#if FM1B_AUDIO_AHEAD
    audio_owed = (int32_t)(now - due) >= 0;
#endif
    return o;
}

int main(void)
{
    uint32_t i, first = 0, at = 0;
#if FM1B_AUDIO_AHEAD
    start(60);
    for (i = 0; i < 2000; i++)
        render(i % 40u == 0 ? 130 : 60);
    want("a render of 130 % now and then: nothing shed, nothing lost", !over && !lost);
    start(60);
    for (i = 0; i < 2000; i++)
        render(i % 40u < 3u ? 110 : 60);
    want("three of 110 % in a row: nothing shed, nothing lost", !over && !lost);
    start(60);
    want("one of 140 %: shed at once", render(140) && !lost);
    start(60);
    want("120 %, then 118 %: the second falls behind, shed", !render(120) && render(118) && !lost);
    start(60);
    for (i = 0; i < 2000; i++)
        render(88);
    want("a steady 88 %: nothing shed", !over && !lost);
    start(60);
    for (i = 0; i < 200 && !over; i++)
        render(97);
    want("a steady 97 %, always on time: shed within 40 blocks (the main loop's time)", over == 1 && i <= 40 && !lost);
    for (i = 0; i < 400; i++)
        render(87);
    want("the shed one brings it to 87 %: no more shed", over == 1);
    start(60);
    for (i = 0; i < 400; i++)
        if (render(97)) {
            if (over == 1)
                first = i;
            if (over == 2)
                at = i;
        }
    want("still 97 %: the next no sooner than 32 blocks later", at - first == 32u && !lost);
    start(60);                                      /* each shed saves 8 % */
    for (i = 0; i < 400; i++)
        render(150 > 8u * over ? 150 - 8u * over : 0);
    printf("       150 %%, 8 %% less each shed: %u sheds, %u blocks lost\n", over, lost);
    want("it ends at 90 % or less, 3 blocks lost at most", over >= 8 && over <= 9 && lost <= 3);
    printf(fails ? "audio-over (a block ahead): %d FAILED\n" : "audio-over (a block ahead): all passed\n", fails);
#else
    (void)first, (void)at;
    start(60);
    for (i = 0; i < 100; i++)
        render(89);
    want("89 %: nothing shed", !over);
    want("91 %: shed, each time", render(91) && render(91) && !render(60) && !lost);
    printf(fails ? "audio-over: %d FAILED\n" : "audio-over: all passed\n", fails);
#endif
    return fails != 0;
}
