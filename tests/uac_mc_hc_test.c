/* SPDX-License-Identifier: MPL-2.0 */
/* USB audio with every channel the app's on the computer's clock (felucca-bsp chip/usb.c UA_MC_HC: FELUCCA_UAC_CH 10
 * with FELUCCA_UAC_HOST_CLOCK; Terykons'): the render's blocks at the I2S rate (44,117.647 Hz) into packets at the USB
 * frames' rate (the strict 44.1 pattern, 44,100 a second), resampled by uac_mc_job. Thirty simulated seconds, a
 * render's frames landing as it ends (it takes a share of its block's time, up to 95 %, the packets going on
 * meanwhile), the I2S off by up to 200 ppm: the ring's fill stays near its target (nothing dropped, nothing repeated),
 * and sines on the master and the tracks come out clean (their residual against the ideal sine); a silent channel
 * comes out as exact silence. With -DFM1B_AUDIO_AHEAD=1 (renders a block ahead may end late: audio_over.c lets them,
 * up to 1.35 blocks from when they came due), bursts of renders over their time as well: the ring's deeper fill never
 * runs dry. (From Terykons 0.42's tests/uac_multi_test.c.)
 *   cc -O2 -w -Ibsp/chip tests/uac_mc_hc_test.c -lm && ./a.out */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#include "../bsp/chip/fm1_usb.h"
#pragma GCC diagnostic pop
#define TEST_FB 0
/* ------------------------------------------------------- the SIE model --- */
static uint8_t regs[5][32], common[16], index_reg, last_read;
static uint8_t *ep4rx_buf;
static uint8_t in_pkt[1024];                            /* the packet queued on EP4 IN */
static uint32_t in_len;
static uint8_t fb_pkt[4];                               /* the packet queued on EP3 IN (the output's feedback) */
static uint32_t fb_len;

static void mock_write(uint32_t r, uint32_t v)
{
    if (r == 14)
        index_reg = (uint8_t)(v & 7u);
    else if (r < 16)
        common[r] = (uint8_t)v;
    else if (index_reg == 0 && r == 17)
        regs[0][17] = 0;                                /* EP0: each request handled at once */
    else if ((index_reg == 4 || (TEST_FB && index_reg == 3)) && r == 17)
        regs[index_reg][17] = (uint8_t)(v & 1u);        /* TxPktRdy until the host takes the packet */
    else if (index_reg == 4 && r == 20)
        regs[4][20] = (uint8_t)(v & 0x10u ? 0u : v);    /* the OUT packet taken */
    else
        regs[index_reg][r] = (uint8_t)v;
}
static void mock_rd(uint32_t r) { last_read = (uint8_t)r; }
static uint32_t mock_dt(void) { return last_read < 16 ? common[last_read] : regs[index_reg][last_read]; }
static void mock_buf(uint32_t ep, void *p) { (void)ep, (void)p; }
static void mock_ep4_txbuf(void *p) { (void)p; }
static void mock_ep4_rxbuf(void *p) { ep4rx_buf = p; }
static void mock_send(uint32_t ep, void *p, uint32_t n)
{
    if (ep == 3u && TEST_FB) {                          /* the feedback */
        assert(n <= sizeof fb_pkt);
        memcpy(fb_pkt, p, n);
        fb_len = n;
    }
}
static void mock_ep4_send(void *p, uint32_t n)
{
    assert(n <= sizeof in_pkt);
    memcpy(in_pkt, p, n);
    in_len = n;
}
static void mock_ep0_send(void *p, uint32_t n) { (void)p, (void)n; }
static void mock_ep0_buf(void *p) { (void)p; }
static void mock_attach(void *p) { (void)p; }
static void mock_nop(void) {}
static void mock_enable(uint32_t m) { (void)m; }
static uint32_t mock_one(void) { return 1; }
static uint32_t mock_zero(void) { return 0; }
static uint32_t mock_line(void) { return 0; }
static void fm1_delay_ms(uint32_t ms) { (void)ms; }

#define fm1_usb_ep_enable mock_enable
#define fm1_usb_ep_txbuf mock_buf
#define fm1_usb_ep_rxbuf mock_buf
#define fm1_usb_ep_send mock_send
#define fm1_usb_ep0_send mock_ep0_send
#define fm1_usb_ep0_buf mock_ep0_buf
#define fm1_usb_ep4_txbuf mock_ep4_txbuf
#define fm1_usb_ep4_rxbuf mock_ep4_rxbuf
#define fm1_usb_ep4_send mock_ep4_send
#define fm1_usb_rx_sync mock_nop
#define fm1_usb_sie_on mock_one
#define fm1_usb_sie_done mock_one
#define fm1_usb_sie_wr_start mock_write
#define fm1_usb_sie_rd_start mock_rd
#define fm1_usb_sie_data mock_dt
#define fm1_usb_reset mock_nop
#define fm1_usb_off mock_nop
#define fm1_usb_attach mock_attach
#define fm1_usb_host_attach mock_attach
#define fm1_usb_line mock_line
#define fm1_usb_sof_take mock_zero
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#define FELUCCA_UAC 1
#define FELUCCA_UAC_48K 0
#define FELUCCA_UAC_OUT 1
#define FELUCCA_UAC_CH 10
#define FELUCCA_UAC_CAPTURE 0
#define FELUCCA_UAC_HOST_CLOCK 1
#define FELUCCA_CDC 0
#define FELUCCA_OTA 0
#define FELUCCA_USB_HOST 0
#define HALF_FRAMES 256u
#define UAC_RAMFN __attribute__((noinline))   /* (the host: no .ram_text) */
static uint32_t uac_test_clock(void) { static uint32_t t; return t += 24000u; }   /* (uac_size: not used here) */
#define FELUCCA_UAC_CLOCK() uac_test_clock()
#include "../bsp/chip/usb.c"

#define FS_IN (24e6 / 544.0)
#define SECONDS 30
#define CH FELUCCA_UAC_CH
static int16_t got[(SECONDS + 1) * 44100 * CH];
static const double FREQ[CH] = {1000, 2000, 500, 700, 1100, 3000, 5000, 7000, 9000, 11000};
static const double AMP[CH] = {0.5, 0.5, 0.25, 0.25, 0.25, 0.25, 0.25, 0.25, 0.25, 0.0};   /* (the last: silent) */

/* the residual of channel c against the best sine at frequency f (Hz at 44,100), over frames a..b: dB under it */
static double snr(uint32_t c, double f, uint32_t a, uint32_t b)
{
    double ss = 0, sc = 0, cc = 0, ys = 0, yc = 0, e = 0, p = 0;
    uint32_t i;
    for (i = a; i < b; i++) {
        double s = sin(2 * M_PI * f * i / 44100.0), k = cos(2 * M_PI * f * i / 44100.0), y = got[i * CH + c];
        ss += s * s, sc += s * k, cc += k * k, ys += y * s, yc += y * k;
    }
    {
        double det = ss * cc - sc * sc, A = (ys * cc - yc * sc) / det, B = (yc * ss - ys * sc) / det;
        for (i = a; i < b; i++) {
            double m = A * sin(2 * M_PI * f * i / 44100.0) + B * cos(2 * M_PI * f * i / 44100.0), y = got[i * CH + c];
            e += (y - m) * (y - m), p += m * m;
        }
    }
    return 10 * log10(p / (e > 0 ? e : 1e-9));
}

/* one run: the I2S that much off its nominal rate (ppm), each render taking that share of its block's time */
static int run(double ppm, double load)
{
    const double fs_in = FS_IN * (1.0 + ppm * 1e-6);
    uint32_t frames = 0, blocks = 0, i, c, lo = 0xFFFFFFFFu, hi = 0, fails = 0, run_n;
    double t_render = 0, t_packet = 0, in_at = 0, t_tap = 0;
    int pending = 0;
    memset(&uac, 0, sizeof uac);
    memset(&rm, 0, sizeof rm);
    ua_w = ua_r = 0;
    usb.config = 1;
    usb.up = 1;
    uac.alt = 1;
    uac.flowing = 1;
    printf(" I2S %+.0f ppm, renders taking %.0f %% of their time\n", ppm, load * 100);
    while (t_packet < SECONDS) {
        if (pending && t_tap <= t_packet) {             /* the render ends: its frames into the ring (the job) */
            uac_mc_job(HALF_FRAMES);
            pending = 0;
            t_render += HALF_FRAMES / fs_in;
            if (++blocks > 3000) {                      /* (after the loop has settled: ~17 s) */
                if (rm.fill < lo) lo = rm.fill;
                if (rm.fill > hi) hi = rm.fill;
            }
        } else if (!pending && t_render <= t_packet) {  /* a render begins: the next 256 frames at the I2S rate */
            int16_t *p;
            uac_render_start();
            p = uac_ch_frame(0, &run_n);
            assert(p && run_n == HALF_FRAMES);
            for (i = 0; i < HALF_FRAMES; i++, in_at += 1)
                for (c = 0; c < CH; c++)
                    p[i * CH + c] = (int16_t)lrint(AMP[c] * sin(2 * M_PI * FREQ[c] * in_at / fs_in) * 32767.0);
            pending = 1;
            t_tap = t_render + load * HALF_FRAMES / fs_in;
        } else {                                        /* a USB frame: one packet */
            uint32_t n = uac_packet(ep4tx);
            memcpy(&got[frames * CH], ep4tx, n * CH * sizeof(int16_t));
            frames += n;
            t_packet += 0.001;
        }
    }
    printf("  %u frames in %d s (%.3f a second), %u renders\n", frames, SECONDS, frames / (double)SECONDS, blocks);
    printf("  ring fill at a render's start %u..%u (within %u..%u), overruns %u, underruns %u\n",
           lo, hi, (unsigned)UA_MC_TGT - 60u, (unsigned)UA_MC_TGT + 60u, rm.overruns, uac.underruns);
    if (rm.overruns || uac.underruns || lo < UA_MC_TGT - 60u || hi > UA_MC_TGT + 60u)
        fails++, printf("FAIL the ring\n");
    if (frames != SECONDS * 44100u)
        fails++, printf("FAIL %u frames, not %u\n", frames, SECONDS * 44100u);
    for (c = 0; c < CH; c++) {   /* the last 10 s, ten windows of 0.1 s; in each the best frequency (the steering's
                                  * slow drift, under 0.01 %, is no fault) */
        double worst = 1e9, f = FREQ[c];
        uint32_t w, j;
        if (AMP[c] == 0) {                              /* silent in: exact silence out */
            uint32_t nz = 0;
            for (i = 0; i < frames; i++)
                nz |= (uint16_t)got[i * CH + c];
            printf("  ch %2u silent: %s\n", c + 1, nz ? "FAIL not silent" : "silence");
            if (nz) fails++;
            continue;
        }
        for (w = 0; w < 10; w++) {
            const uint32_t a = (SECONDS - 10) * 44100u + w * 44100u;
            double best = -1e9, at = 0, span = 1e-5;
            uint32_t r;
            for (r = 0; r < 4u; r++, span /= 10) {   /* the best frequency: 41 tries a step, each 10x finer */
                double c0 = at;
                for (j = 0; j <= 40u; j++) {
                    double x = c0 + (j - 20.0) * span, s = snr(c, f * (1.0 + x), a, a + 4410u);
                    if (s > best) best = s, at = x;
                }
            }
            if (best < worst) worst = best;
        }
        printf("  ch %2u %6.0f Hz: worst residual %.1f dB under the sine\n", c + 1, FREQ[c], worst);
        if (worst < (FREQ[c] <= 3000 ? 65.0 : 60.0))
            fails++, printf("FAIL ch %u\n", c + 1);
    }
    return fails;
}

#if defined(FM1B_AUDIO_AHEAD) && FM1B_AUDIO_AHEAD
/* renders of 60 % of their time, but every 50th and the burst - 1 after it of heavy; each begins when it is due and the
 * last one has ended -> 1: the ring ran dry or over, or a render ended later than the app would let it */
static int late(double ppm, double heavy, uint32_t burst)
{
    const double half = HALF_FRAMES / (FS_IN * (1.0 + ppm * 1e-6));
    double due = 0, begin = 0, end = 0, t_packet = 0, worst = 0;
    uint32_t blocks = 0, run_n, dry = 0;
    int pending = 0;
    memset(&uac, 0, sizeof uac);
    memset(&rm, 0, sizeof rm);
    ua_w = ua_r = 0;
    usb.config = usb.up = 1;
    uac.alt = uac.flowing = 1;
    while (t_packet < SECONDS) {
        if (pending && end <= t_packet) {
            uac_mc_job(HALF_FRAMES);
            pending = 0;
            if ((end - due) / half > worst)
                worst = (end - due) / half;
            due = ++blocks * half;
            begin = due > end ? due : end;
        } else if (!pending && begin <= t_packet) {
            uac_render_start();
            memset(uac_ch_frame(0, &run_n), 1, sizeof(int16_t) * CH * HALF_FRAMES);
            end = begin + half * (blocks % 50u < burst ? heavy : 0.6);
            pending = 1;
        } else {
            uac_packet(ep4tx);
            t_packet += 0.001;
        }
    }
    dry = uac.underruns;
    printf(" I2S %+.0f ppm, %u renders in a row of %.0f %%: the latest ends %.2f blocks after it came due, underruns %u, "
           "overruns %u\n", ppm, burst, heavy * 100, worst, dry, rm.overruns);
    if (dry || rm.overruns || worst > 1.35)
        return printf("FAIL late renders\n"), 1;
    return 0;
}
#endif

int main(void)
{
    int fails = run(0, 0.1) + run(200, 0.6) + run(-200, 0.95);
#if defined(FM1B_AUDIO_AHEAD) && FM1B_AUDIO_AHEAD
    fails += late(0, 1.3, 1) + late(200, 1.1, 3) + late(-200, 1.05, 6) + late(-200, 1.3, 1);
#endif
    printf(fails ? "uac_mc_hc: FAILED\n" : "uac_mc_hc: ok\n");
    return fails != 0;
}
