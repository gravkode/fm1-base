/* SPDX-License-Identifier: MPL-2.0 */
/* usb_window.c (device/): flash windows between the packets of 10 USB audio channels, on a model of the bus,
 * the 0.1 ms tick, the audio renders and the second core's jobs. Not the chip: the times are those measured on an FM-1. */
#include <stdio.h>
#include <stdint.h>

#define FM1_TICKS_PER_US 24u
#define FM1B_CPU2 1
static uint32_t fm1_ticks(void);
static int taken, reading;
static int usb_audio_taken(void) { return taken; }
static int plat_cpu2_busy(void);
static uint32_t irq_save(void);
static void irq_restore(uint32_t f);
static uint32_t irq_open(uint32_t f);
static void fm1_wdt_feed(void) { }
static void pass_us(uint32_t n);
#include "usb_window.c"

static uint32_t on_bus_us = 600u;                   /* a packet, us (its stuffed bits: 700 at most) */
#define LOAD 100u                                   /* the tick that loads one */
#define JOB 870u                                    /* the second core's, once a block */
#define BLOCK 5805u
static uint32_t render_us = 3900u;                  /* the audio interrupt's, the ticks nested in it */
static uint32_t us, phase, tick_at, block_at, job_end, bus_free, missed, sent, lcg;
static int queued, on_bus, on = 1, in_tick, in_render;
static int plat_cpu2_busy(void) { pass_us(1); return us < job_end; }
static void tick(void)
{
    tick_at = us / 100u * 100u + 100u;
    if (queued || on_bus)
        return;
    in_tick = 1;
    pass_us(LOAD);
    in_tick = 0;
    queued = 1;
    uac_queued_at = 0xFFF00000u + us * FM1_TICKS_PER_US;
}
static void render(void)                            /* a job handed to the second core at its end */
{
    block_at += BLOCK;
    in_render = 1;
    pass_us(render_us);
    in_render = 0;
    job_end = us + JOB;
}
static void irqs(void)                              /* what is due, if the interrupts are on */
{
    if (on && !in_tick && us >= tick_at)
        tick();
    if (on && !in_tick && !in_render && us >= block_at)
        render();
}
static void pass_us(uint32_t n)
{
    while (n--) {
        us++;
        if (on_bus && us == bus_free)
            on_bus = 0;
        if (reading && us % 1000u == phase) {       /* the computer's token */
            if (queued) {
                queued = 0;
                on_bus = 1;
                bus_free = us + on_bus_us;
                sent++;
            } else
                missed++;
        }
        irqs();
    }
}
static uint32_t fm1_ticks(void)
{
    lcg = lcg * 1103515245u + 12345u;
    if (lcg >> 30 == 0u)                            /* (a call is far less than a microsecond) */
        pass_us(1);
    return 0xFFF00000u + us * FM1_TICKS_PER_US;     /* (wraps on the way) */
}
static uint32_t irq_save(void) { const uint32_t f = (uint32_t)on; on = 0; return f; }
static void irq_restore(uint32_t f) { on = (int)f; }   /* (the next one is taken a moment later: pass_us) */
static uint32_t irq_open(uint32_t f)                /* (unity.c) */
{
    const uint32_t t0 = us;
    irq_restore(f);
    while (us == t0)
        pass_us(1);
    return irq_save();
}
static void window(uint32_t n)                      /* as fl_erase_window */
{
    const uint32_t f = irq_save();
    usb_window_enter();
    while (us < job_end)                            /* (cpu2_flash_wait) */
        pass_us(1);
    pass_us(n + 100u);                              /* (its suspend, the flash's mode and the cache) */
    irq_restore(f);
    pass_us(20);
}
static uint32_t erase(uint32_t slice, int paced)    /* 17.4 ms of erasing -> us it took */
{
    const uint32_t from = us;
    uint32_t left = 17400u;
    while (left) {
        const uint32_t k = left < slice ? left : slice;
        if (paced)
            usb_window_wait();
        window(k);
        left -= k;
    }
    return us - from;
}
static int fails;
static void want(const char *what, int ok, uint32_t v)
{
    printf("  %s %s (%u)\n", ok ? "ok  " : "FAIL", what, (unsigned)v);
    fails += !ok;
}
int main(void)
{
    uint32_t dense, t, i;
    taken = reading = 1;
    for (dense = 0; dense < 3u; dense++) {
        static const uint32_t R[3] = {700u, 3900u, 4200u};
        uint32_t lost = 0, longest = 0, lost_any = 0, clean_any = 0, runs = 0;
        char what[96];
        render_us = R[dense];
        for (phase = 0; phase < 1000u; phase += 37u)
            for (i = 0; i < 6u; i++, runs++) {      /* (each a new place in the block and the tick) */
                on_bus_us = i & 1u ? 700u : 600u;
                pass_us(20000u + 811u * i);
                missed = 0;
                t = erase(450u, 1);
                pass_us(3000);
                lost += missed;
                longest = t > longest ? t : longest;
                if (dense > 0u)
                    continue;
                pass_us(20000);
                missed = 0;
                erase(200u, 0);
                pass_us(3000);
                lost_any += missed;
                clean_any += !missed;
            }
        snprintf(what, sizeof what, "renders of %u us: windows after a packet, none lost, whatever the phase", (unsigned)R[dense]);
        want(what, lost == 0 && runs == 168u, lost);
        want("  such an erase takes 1 s at most", longest < 1000000u, longest);
        if (dense < 1u)
            want("  windows of 0.2 ms anywhere lose packets in every erase (the model can tell)", clean_any == 0, lost_any / runs);
    }
    phase = 500u;
    render_us = 4800u;                              /* (with the job after it, a whole block: no place) */
    usb_window_late = 0;
    t = erase(450u, 1);
    want("renders that leave no place: the erase goes on, 1.2 s at most", t < 1200000u && usb_window_late > 0u, t);
    render_us = 3900u;
    reading = 0;
    pass_us(5000);
    t = erase(450u, 1);
    want("the computer stopped reading: the erase goes on", t < 200000u, t);
    taken = 0;
    t = us;
    usb_window_wait();
    want("no USB audio taken: no wait", us - t <= 2u, us - t);
    puts(fails ? "usb-window: FAILED" : "usb-window: all passed");
    return fails != 0;
}
