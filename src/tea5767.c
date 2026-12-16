/*
 * tea5767.c - Linux i2c-dev implementation of the TEA5767 driver.
 */
#include "tea5767.h"

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <math.h>

static int write_regs(tea5767_t *r)
{
    uint8_t b[5];

    b[0] = (uint8_t)((r->pll >> 8) & 0x3F);
    if (r->muted)      b[0] |= 0x80;

    b[1] = (uint8_t)(r->pll & 0xFF);

    b[2] = 0;
    if (r->high_side)  b[2] |= 0x10;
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
     * Retry briefly: right after Grove power-up the module can need a few ms
     * before it answers on the bus. */
    uint8_t probe = 0;
    for (int attempt = 0; attempt < 10; attempt++)
    {
        if (write(r->fd, &probe, 0) >= 0)
            return 0;
        usleep(20 * 1000);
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
    const double f_ref = r->use_32k ? 32768.0 : 50000.0;
    const double num = 4.0 * (mhz * 1000000.0 + (r->high_side ? 225000.0 : -225000.0));
    long n = (long)llround(num / f_ref);
    if (n < 0) n = 0;
    if (n > 0x3FFF) n = 0x3FFF;

    r->pll = (uint16_t)(n & 0x3FFF);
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
    r->level       = (s[3] >> 4) & 0x0F;
    r->ci          = s[3] & 0x0E;
    return 0;
}

int tea5767_signal_percent(const tea5767_t *r)
{
    return (int)r->level * 100 / 15;
}
