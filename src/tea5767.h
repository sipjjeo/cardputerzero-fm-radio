/*
 * tea5767.h - TEA5767HN FM stereo receiver driver over Linux i2c-dev.
 *
 * The chip is a pure analog FM receiver: there is no volume register, no
 * RDS decoder and no digital audio path.  Everything this driver touches are
 * the real register bits of the chip (tuning, search mode, soft mute,
 * high-cut control, stereo noise cancelling, de-emphasis, injection side).
 *
 * Register layout (datasheet TEA5767HN):
 *   byte 1: MUTE(7) SM(6) PLL[13:8]
 *   byte 2: PLL[7:0]
 *   byte 3: SUD(7) SSL1(6) SSL0(5) HLSI(4) MS(3) MR(2) ML(1) SWP1(0)
 *   byte 4: SWP2(7) STBY(6) BL(5) XTAL(4) SMUTE(3) HCC(2) SNC(1) SI(0)
 *   byte 5: PLLREF(7) DTC(6) ...
 *
 * Read status:
 *   byte 1: RF/ready(7) BLF(6) PLL[13:8]
 *   byte 2: PLL[7:0]
 *   byte 3: STEREO(7) IF[6:0]
 *   byte 4: LEV[3:0] CI[3:1] 0
 *   byte 5: 0
 */
#ifndef FM_TEA5767_H
#define FM_TEA5767_H

#include <stdint.h>

#define TEA5767_ADDR 0x60

/* Poll callback used while the chip runs a hardware search.
 * Return non-zero to abort the search. */
typedef int (*tea5767_poll_fn)(void *ctx);

typedef struct {
    int fd;
    uint16_t pll;
    double tuned_frequency;

    int high_side;       /* high-side LO injection (HLSI)     */
    int use_32k;         /* 32.768 kHz crystal                */
    int muted;           /* MUTE                              */
    int forced_mono;     /* MS                                */
    int standby;         /* STBY                              */
    int soft_mute;       /* SMUTE                             */
    int hcc;             /* high-cut control                  */
    int snc;             /* stereo noise cancellation         */
    int de75;            /* DTC: 75 us de-emphasis (else 50)  */

    /* read-back status */
    int ready;
    int band_limit;
    int stereo;
    uint8_t level;      /* 0..15 signal level                */
    uint8_t if_counter;
    uint8_t ci;
} tea5767_t;

int  tea5767_open(tea5767_t *r, const char *i2c_dev);
void tea5767_close(tea5767_t *r);

int  tea5767_set_frequency(tea5767_t *r, double mhz);
int  tea5767_apply(tea5767_t *r);          /* write the config bits now */
void tea5767_set_muted(tea5767_t *r, int on);
void tea5767_set_forced_mono(tea5767_t *r, int on);
void tea5767_set_standby(tea5767_t *r, int on);

/* Read the 5-byte status word; returns 0 on success. */
int  tea5767_update(tea5767_t *r);

int  tea5767_signal_percent(const tea5767_t *r);

uint16_t tea5767_mhz_to_pll(const tea5767_t *r, double mhz);
double   tea5767_pll_to_mhz(const tea5767_t *r, uint16_t pll);

/* Fresh IF-counter measurement: write the current registers, wait for the
 * chip's 15.6 ms counting window, read the status back.  Returns 0 on
 * success (r->if_counter holds the fresh 7-bit count). */
int  tea5767_measure_if(tea5767_t *r, int wait_ms);

/* Add delta PLL counts to the tuned frequency (fine centring). */
int  tea5767_nudge_pll(tea5767_t *r, int delta);

/* Hardware auto-search (SM bit): the chip itself sweeps the band and stops
 * on the first station whose level reaches the selected stop level.
 * up: +1 upward / -1 downward.  stop_level: 0..3 (datasheet SSL code).
 * Returns 1 station found, 0 band limit reached, -1 error or cancelled.
 * On success r->pll / r->tuned_frequency / level / stereo hold the result. */
int  tea5767_search(tea5767_t *r, int up, int stop_level,
                    tea5767_poll_fn poll, void *ctx);

#endif /* FM_TEA5767_H */
