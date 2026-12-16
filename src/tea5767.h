/*
 * tea5767.h - TEA5767HN FM stereo receiver driver over Linux i2c-dev.
 *
 * Ported from the Cardputer (ESP32-S3) Arduino driver.  The chip is a pure
 * analog FM receiver: there is no volume register, no RDS decoder and no
 * digital audio output.  This driver only does PLL tuning, configuration
 * bits and status readback.
 *
 * Register layout (datasheet TEA5767HN):
 *   byte 1: MUTE(7) SM(6) PLL[13:8]
 *   byte 2: PLL[7:0]
 *   byte 3: SUD(7) SSL1(6) SSL0(5) HLSI(4) MS(3) MR(2) ML(1) SWP1(0)
 *   byte 4: SWP2(7) STBY(6) BL(5) XTAL(4) SMUTE(3) HCC(2) SNC(1) SI(0)
 *   byte 5: PLLREF(7) ... DTC(6) ...
 *
 * Read status:
 *   byte 1: RF(7) BLF(6) PLL[13:8]
 *   byte 2: PLL[7:0]
 *   byte 3: STEREO(7) IF[6:0]
 *   byte 4: LEV[3:0] CI[3:1] 0
 *   byte 5: 0
 */
#ifndef FM_TEA5767_H
#define FM_TEA5767_H

#include <stdint.h>

#define TEA5767_ADDR 0x60

typedef struct {
    int fd;
    uint16_t pll;
    double tuned_frequency;

    int high_side;       /* high-side LO injection            */
    int use_32k;         /* 32.768 kHz crystal (else 13 MHz)   */
    int muted;
    int forced_mono;
    int standby;
    int soft_mute;
    int hcc;             /* high-cut control                  */
    int snc;             /* stereo noise cancellation         */
    int de75;            /* 75 us de-emphasis (else 50 us)    */

    /* read-back status */
    int ready;
    int band_limit;
    int stereo;
    uint8_t level;      /* 0..15 signal level                */
    uint8_t if_counter;
    uint8_t ci;
} tea5767_t;

/* Open /dev/i2c-N and probe the chip. Returns 0 on success. */
int  tea5767_open(tea5767_t *r, const char *i2c_dev);
void tea5767_close(tea5767_t *r);

int  tea5767_set_frequency(tea5767_t *r, double mhz);
void tea5767_set_muted(tea5767_t *r, int on);
void tea5767_set_forced_mono(tea5767_t *r, int on);
void tea5767_set_standby(tea5767_t *r, int on);

/* Read the 5-byte status word; returns 0 on success. */
int  tea5767_update(tea5767_t *r);

int  tea5767_signal_percent(const tea5767_t *r);

#endif /* FM_TEA5767_H */
