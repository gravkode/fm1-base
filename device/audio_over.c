/* SPDX-License-Identifier: MPL-2.0 */
/* When a render took too long, so the app must shed something (APP_OVERLOAD; main_fm1.c, after each render in the audio
 * interrupt). Included by main_fm1.c and by tests/audio_over_test.c. Times in fm1_ticks (24 MHz), HALF_FRAMES a block.
 *
 * Rendered into its own half (or aside, copied in at its end): over 90 % of the block's time, each time.
 *
 * A block ahead (FM1B_AUDIO_AHEAD): a block over its time costs nothing while the ones after it catch up, so
 *  - the renders behind: from when the half came due to its render's end, over 1.35 blocks (at 2 it is lost), and this
 *    one not catching up (over 90 % itself), each time;
 *  - the load, smoothed over ~16 blocks, over 90 %: the renders may still be on time, but the main loop (the screen, the
 *    knobs) gets too little. Once, then AUDIO_OVER_REST blocks for the smoothed load to show what that saved. */
#ifndef FM1B_AUDIO_AHEAD
#define FM1B_AUDIO_AHEAD 0
#endif
#if FM1B_AUDIO_AHEAD
#define AUDIO_BLOCK_TICKS (HALF_FRAMES * 544u)
#define AUDIO_OVER_REST 32u
static uint32_t audio_due;                          /* when the half being served came due */
static uint8_t audio_owed;                          /* the next half was due already as the last render returned */
static uint8_t audio_over_rest;

static void audio_over_begin(uint32_t now)          /* a half served, now: due now, or a block after the last one */
{
    audio_due = audio_owed ? audio_due + AUDIO_BLOCK_TICKS : now;
}
#endif

static uint32_t audio_over(uint32_t now, uint32_t us, uint32_t budget, uint32_t load_q12)   /* the render ended */
{
#if FM1B_AUDIO_AHEAD
    if (audio_over_rest)
        audio_over_rest--;
    if (now - audio_due > AUDIO_BLOCK_TICKS * 27u / 20u && us > budget * 9u / 10u)
        return 1;
    if (audio_over_rest || load_q12 <= 4096u * 9u / 10u)
        return 0;
    audio_over_rest = AUDIO_OVER_REST;
    return 1;
#else
    (void)now, (void)load_q12;
    return us > budget * 9u / 10u;
#endif
}
