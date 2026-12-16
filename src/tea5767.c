/*
 * tea5767.c - Linux i2c-dev implementation of the TEA5767HN driver.
 */
#include "tea5767.h"

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <math.h>

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static int write_regs(tea5767_t *r)
{
    uint8_t b[5];

    b[0] = (uint8_t)((r->pll >> 8) & 0x3F);
    if (r->muted)      b[0] |= 0x80;

    b[1] = (uint8_t)(r->pll & 0xFF);

    b[2] = 0;
    /* HLSI (bit 4), MS (bit 3) */
    if (r->high_side)   b[2] |= 0x10;
    if (r->forced_mono) b[2] |= 0x08;

    b[3] = 0;
    if (r->use_32k)    b[3] |= 0x10;
    if (r->standby)    b[3] |= 0x40;
    if (r->soft_mute)  b[3] |= 0x08;
    if (r->hcc)        b[3] |= 0x04;
    if (r->snc)        b[3] |= 0x02;

    b[4] = r->de75 ? 0x40 : 0x00;

    if (r->fd < 0)
        return -1;
    if (write(r->fd, b, 5) != 5)
        return -1;
    return 0;
}

int tea5767_apply(tea5767_t *r)
{
    return write_regs(r);
}

uint16_t tea5767_mhz_to_pll(const tea5767_t *r, double mhz)
{
    const double f_ref = r->use_32k ? 32768.0 : 50000.0;
    const double off = r->high_side ? 225000.0 : -225000.0;
    const double num = 4.0 * (mhz * 1000000.0 + off);
    long n = (long)llround(num / f_ref);
    if (n < 0) n = 0;
    if (n > 0x3FFF) n = 0x3FFF;
    return (uint16_t)n;
}

double tea5767_pll_to_mhz(const tea5767_t *r, uint16_t pll)
{
    const double f_ref = r->use_32k ? 32768.0 : 50000.0;
    const double off = r->high_side ? 225000.0 : -225000.0;
    return ((double)(pll & 0x3FFF) * f_ref / 4.0 - off) / 1e6;
}

int tea5767_open(tea5767_t *r, const char *i2c_dev)
{
    memset(r, 0, sizeof(*r));
    r->fd = -1;

    r->high_side   = 1;
    r->use_32k      = 1;
    r->soft_mute    = 1;
    r->hcc          = 1;
    r->snc          = 1;
    r->de75         = 0;

    if (i2c_dev == NULL || *i2c_dev == '\0')
        i2c_dev = "/dev/i2c-1";

    r->fd = open(i2c_dev, O_RDWR);
    if (r->fd < 0)
        return -1;

    if (ioctl(r->fd, I2C_SLAVE, TEA5767_ADDR) < 0)
    {
        close(r->fd);
        r->fd = -1;
        return -1;
    }

    /* Probe: a zero-byte transaction succeeds when the ACK comes back.
     * Retry for ~1.2 s: after a Grove power cycle the module can take up to
     * ~100 ms before it answers, and a marginal 5V rail needs a few tries. */
    uint8_t probe = 0;
    for (int attempt = 0; attempt < 40; attempt++)
    {
        if (write(r->fd, &probe, 0) >= 0)
            return 0;
        usleep(30 * 1000);
    }
    close(r->fd);
    r->fd = -1;
    return -1;
}

void tea5767_close(tea5767_t *r)
{
    if (r->fd >= 0)
        close(r->fd);
    r->fd = -1;
}

int tea5767_set_frequency(tea5767_t *r, double mhz)
{
    r->pll = tea5767_mhz_to_pll(r, mhz);
    r->tuned_frequency = mhz;
    return write_regs(r);
}

void tea5767_set_muted(tea5767_t *r, int on)
{
    r->muted = on ? 1 : 0;
    write_regs(r);
}

void tea5767_set_forced_mono(tea5767_t *r, int on)
{
    r->forced_mono = on ? 1 : 0;
    write_regs(r);
}

void tea5767_set_standby(tea5767_t *r, int on)
{
    r->standby = on ? 1 : 0;
    write_regs(r);
}

int tea5767_update(tea5767_t *r)
{
    uint8_t s[5];

    if (r->fd < 0)
        return -1;
    if (read(r->fd, s, 5) != 5)
        return -1;

    r->ready       = (s[0] & 0x80) != 0;
    r->band_limit  = (s[0] & 0x40) != 0;
    r->pll         = (uint16_t)(((s[0] & 0x3F) << 8) | s[1]);
    r->stereo      = (s[2] & 0x80) != 0;
    r->if_counter  = s[2] & 0x7F;
    r->level       = (uint8_t)((s[3] >> 4) & 0x0F);
    r->ci          = s[3] & 0x0E;
    return 0;
}

int tea5767_signal_percent(const tea5767_t *r)
{
    return (int)r->level * 100 / 15;
}

int tea5767_search(tea5767_t *r, int up, int stop_level,
                   tea5767_poll_fn poll, void *ctx)
{
    uint8_t b[5];

    if (r->fd < 0)
        return -1;
    if (stop_level < 0) stop_level = 0;
    if (stop_level > 3) stop_level = 3;

    /* MUTE=1 during the sweep so the user hears no tuning noise,
     * SM=1 starts the chip's own search, SSL selects the stop level. */
    b[0] = (uint8_t)(0x80 | 0x40 | ((r->pll >> 8) & 0x3F));
    b[1] = (uint8_t)(r->pll & 0xFF);
    b[2] = (uint8_t)((up ? 0x80 : 0x00) | ((stop_level & 3) << 5) |
                     (r->high_side ? 0x10 : 0x00) |
                     (r->forced_mono ? 0x08 : 0x00));
    b[3] = (uint8_t)((r->use_32k ? 0x10 : 0x00) |
                     (r->standby ? 0x40 : 0x00) |
                     (r->soft_mute ? 0x08 : 0x00) |
                     (r->hcc ? 0x04 : 0x00) |
                     (r->snc ? 0x02 : 0x00));
    b[4] = r->de75 ? 0x40 : 0x00;

    if (write(r->fd, b, 5) != 5)
        return -1;

    /* Give the tuner time to pick up the new command before polling the
     * ready flag, then poll until the search finishes. */
    double t0 = now_ms();
    for (int i = 0; i < 4; i++)
    {
        if (poll != NULL && poll(ctx))
            return -1;
        usleep(10 * 1000);
    }

    for (;;)
    {
        uint8_t s[5];
        if (poll != NULL && poll(ctx))
            return -1;
        if (read(r->fd, s, 5) == 5 && (s[0] & 0x80))
        {
            r->ready = 1;
            r->band_limit = (s[0] & 0x40) != 0;
            r->pll = (uint16_t)(((s[0] & 0x3F) << 8) | s[1]);
            r->tuned_frequency = tea5767_pll_to_mhz(r, r->pll);
            r->stereo = (s[2] & 0x80) != 0;
            r->if_counter = s[2] & 0x7F;
            r->level = (uint8_t)((s[3] >> 4) & 0x0F);
            r->ci = (uint8_t)(s[3] & 0x0E);
            return r->band_limit ? 0 : 1;
        }
        if (now_ms() - t0 > 8000.0)
            return -1;
        usleep(8000);
    }
}
