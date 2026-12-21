/* SPDX-License-Identifier: MPL-2.0 */
/* When a flash window (its interrupts off) begins while a computer takes USB audio of more than 2 channels
 * (FM1B_ERASE_SLICED; unity.c). Included by unity.c and by tests/usb_window_test.c.
 *
 * A packet of 10 channels is ~0.6 ms of its 1 ms frame on the bus and must be queued by the tick (0.1 ms) between the
 * end of one and the next frame's token. A window begun anywhere falls on that moment again and again: every packet of
 * an erase lost (its 17 ms made ~80 by the windows), and a Mac then replays its old buffer for 0.3 to 0.5 s. Begun soon
 * after a packet was queued, a window of ~0.55 ms ends in time for the next one: queued up to 0.2 ms before a token, the
 * packet leaves the bus up to 0.7 ms after it (0.6, and its stuffed bits), and the next has until the end of that frame.
 * So a window may begin 0.25 ms after a packet was queued and end 0.6 ms into the frame, ~0.15 ms to spare. Measured on
 * an FM-1, 2026-12-21, a Mac recording 10 channels and playing 2. A computer that only plays: the same, from the packet
 * just taken in. */
static volatile uint32_t uac_queued_at;           /* (main_fm1.c, the tick: when the last packet was queued) */
#define USB_WINDOW_FRESH_US 250u                  /* queued this long ago at most */
#define USB_WINDOW_IDLE_US 5000u                  /* none for this long: the computer stopped reading, no waiting */
#define USB_WINDOW_WAIT_US 60000u                 /* no longer than this: renders that take nearly their whole block, and the
                                                   * second core's job after each, leave no place for a few blocks */
#define USB_WINDOW_LATE_US 6000u                  /* none found in that time: for a second a block each at most, and packets
                                                   * are lost, rather than the main loop held for seconds */
static uint32_t usb_window_late, usb_window_late_at;   /* windows begun without a place; when the last was */
static uint8_t usb_window_on;                     /* the next window waits for its place, */
static uint32_t usb_window_irq;                   /* with the interrupts as they were (on) */

/* main loop, the interrupts on, right before a window */
static void usb_window_wait(void)
{
    if (!usb_audio_taken())
        return;
    usb_window_irq = irq_save();
    irq_restore(usb_window_irq);
    usb_window_on = 1;
}
/* in the window, the interrupts off (FM1_FLASH_ENTER): on again until its place has come. Looked for with them off, so
 * nothing comes between that and the window: an audio render there (~4 ms) left it anywhere, and with the second core's
 * job to wait out (~0.4 to 0.9 ms) it was too long too */
static void usb_window_enter(void)
{
    const uint32_t t0 = fm1_ticks();
    if (!usb_window_on)
        return;
    usb_window_on = 0;
    fm1_wdt_feed();
    const uint32_t wait = usb_window_late && t0 - usb_window_late_at < 1000000u * FM1_TICKS_PER_US ? USB_WINDOW_LATE_US
                                                                                                   : USB_WINDOW_WAIT_US;
    while (fm1_ticks() - t0 < wait * FM1_TICKS_PER_US) {
        const uint32_t age = fm1_ticks() - uac_queued_at;
        if (age > USB_WINDOW_IDLE_US * FM1_TICKS_PER_US)
            return;
        if (age < USB_WINDOW_FRESH_US * FM1_TICKS_PER_US
#if defined FM1B_CPU2 && FM1B_CPU2
            && !plat_cpu2_busy()
#endif
        )
            return;
        (void)irq_open(usb_window_irq);
    }
    usb_window_late++;
    usb_window_late_at = fm1_ticks();
}
