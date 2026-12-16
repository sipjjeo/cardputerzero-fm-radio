/*
 * main.c - CardputerZero FM radio app entry point (TEA5767 over I2C1).
 *
 * Hardware:
 *   - CardputerZero (RPi CM0, aarch64, 320x170 ST7789V panel)
 *   - TEA5767 FM module on the Grove port: I2C1 SDA=G2, SCL=G3, addr 0x60
 *
 * Audio note:
 *   The TEA5767 is a pure analog receiver.  Its L/R audio comes out of the
 *   module's own headphone/speaker; this app controls tuning and shows the
 *   status on the Zero panel.  There is no volume register on the chip.
 */
#include "radio.h"
#include "ui.h"
#include "keys.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile int g_exit = 0;

static void on_signal(int sig)
{
    (void)sig;
    g_exit = 1;
}

static fm_app_t   g_app;
static fm_keys_t  g_keys;
static ui_panel_t g_panel;

/* Called every ~5 ms from settle()/hardware search while a scan or seek is
 * blocking the main loop: keep keyboard polling alive (DEL = cancel, SIGTERM
 * = quit) and repaint the scan screen so the frequency read-out moves with
 * the tuner instead of freezing until the scan is over. */
static double g_scan_draw_ms = 0.0;

static int scan_poll(void *ctx)
{
    fm_app_t *app = (fm_app_t *)ctx;
    keys_poll(&g_keys, app, 1);
    if (g_exit) app->cancelled = 1;
    double now = fm_now_ms();
    if (now - g_scan_draw_ms >= 25.0)
    {
        g_scan_draw_ms = now;
        ui_draw(&g_panel, app);
    }
    return app->cancelled ? 1 : 0;
}

/* CardputerZero: the Grove (HY2.0-4P) port powers up in UART mode with its
 * 5V rail off (Settings > ExtPort in APPLaunch toggles the same switches).
 * Switch it to I2C1 (G4 high) and turn the 5V rail on so a TEA5767 module
 * plugged into the Grove port answers on /dev/i2c-1.  Both sysfs files are
 * writable by the desktop user (gpio group); missing files are ignored. */
static int grove_led_get(const char *path)
{
    FILE *f = fopen(path, "r");
    int v = -1;
    if (f != NULL)
    {
        if (fscanf(f, "%d", &v) != 1)
            v = -1;
        fclose(f);
    }
    return v;
}

static void grove_led_set(const char *path, int on)
{
    FILE *f = fopen(path, "w");
    if (f != NULL)
    {
        fputs(on ? "1" : "0", f);
        fclose(f);
    }
}

static void grove_enable_i2c(void)
{
    static const char *const files[] = {
        "/sys/class/leds/grove_5v_out/brightness",
        "/sys/class/leds/grove_fun/brightness",
    };
    const int n = (int)(sizeof(files) / sizeof(files[0]));

    /* Already powered and muxed to I2C1 (normal case when the app is launched
     * from APPLaunch after a previous session or after Settings > ExtPort):
     * leave the switches untouched so the module keeps its lock and the app
     * does not pay for a needless power cycle. */
    int all_on = 1;
    for (int i = 0; i < n; i++)
    {
        if (grove_led_get(files[i]) <= 0)
            all_on = 0;
    }
    if (all_on)
        return;

    /* Cold or half-powered state: switch both rails off, let the 5V rail
     * discharge, then bring the 5V rail up first and the I2C mux second.
     * The TEA5767 needs ~100 ms after power-up before it answers, so the
     * probe in tea5767_open keeps retrying for about a second. */
    for (int i = 0; i < n; i++)
        grove_led_set(files[i], 0);
    usleep(150 * 1000);
    grove_led_set(files[0], 1);
    usleep(100 * 1000);
    grove_led_set(files[1], 1);
    usleep(100 * 1000);
}

/* Leaving the app: cut the Grove power rail so an always-plugged TEA5767
 * module is only powered while this app is on screen. */
static void grove_power_off(void)
{
    grove_led_set("/sys/class/leds/grove_5v_out/brightness", 0);
    usleep(20 * 1000);
    grove_led_set("/sys/class/leds/grove_fun/brightness", 0);
}

static void app_shutdown(void)
{
    tea5767_set_muted(&g_app.radio, 1);
    tea5767_close(&g_app.radio);
    grove_power_off();
    keys_close(&g_keys);
    ui_close(&g_panel);
}

/* Run the deferred TEA5767 tuning steps after a retune has settled:
 * 1) automatic image-frequency injection side selection (when IMAGE SIDE
 *    is AUTO), 2) IF-counter centring (digital AFC). */
static void service_tuning(double *last_poll)
{
    if (g_app.scan_active || g_app.cancelled)
        return;
    double now = fm_now_ms();
    if (g_app.hilo_pending && now - g_app.tune_ms >= 120.0)
    {
        g_app.hilo_pending = 0;
        fm_auto_image_side(&g_app);
        g_app.tune_ms = fm_now_ms();
        g_app.afc_pending = 1;
        *last_poll = 0.0;
    }
    else if (g_app.afc_pending && now - g_app.tune_ms >= 150.0)
    {
        g_app.afc_pending = 0;
        fm_afc_align(&g_app);
        *last_poll = 0.0;
    }
}

static void usage(const char *argv0)
{
    fprintf(stderr,
        "Usage: %s [--fb <dev|none>] [--i2c <dev>] [--stations <file>] [--no-scan]\n"
        "       [--shot <ppm>] [--demo <main|scan|entry|menu|weak>]\n",
        argv0);
}

int main(int argc, char **argv)
{
    const char *fbdev = NULL;
    const char *i2cdev = NULL;
    const char *stations = NULL;
    const char *shot = NULL;
    const char *demo = NULL;
    int no_scan = 0;

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--fb") == 0 && i + 1 < argc)      fbdev = argv[++i];
        else if (strcmp(argv[i], "--i2c") == 0 && i + 1 < argc) i2cdev = argv[++i];
        else if (strcmp(argv[i], "--stations") == 0 && i + 1 < argc) stations = argv[++i];
        else if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc) shot = argv[++i];
        else if (strcmp(argv[i], "--no-scan") == 0) no_scan = 1;
        else if (strcmp(argv[i], "--demo") == 0 && i + 1 < argc) demo = argv[++i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0)
        {
            usage(argv[0]); return 0;
        }
        else
        {
            usage(argv[0]); return 1;
        }
    }

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    if (stations == NULL)
    {
        const char *conf_dir = getenv("FM_CONF_DIR");
        if (conf_dir == NULL) conf_dir = getenv("HOME");
        if (conf_dir != NULL)
        {
            static char path[256];
            snprintf(path, sizeof(path), "%s/.config/fmradio/RadioSta.txt",
                     conf_dir[0] ? conf_dir : ".");
            stations = path;
        }
    }

    if (ui_open(&g_panel, fbdev) < 0)
    {
        fprintf(stderr, "fmradio: no usable framebuffer (set FM_FB=/dev/fbN)\n");
        return 1;
    }
    keys_open(&g_keys, NULL);

    fm_init(&g_app, stations);
    g_app.poll = scan_poll;
    g_app.poll_ctx = &g_app;

    grove_enable_i2c();
    if (tea5767_open(&g_app.radio, i2cdev != NULL ? i2cdev : getenv("FM_I2C")) < 0)
        fprintf(stderr, "fmradio: TEA5767 not found on I2C (control only, UI still starts)\n");

    if (fm_load_saved(&g_app, 0))
        fm_copy_saved_to_nav(&g_app);
    else
        g_app.mode = MODE_SCANNED;

    fm_settings_load(&g_app);
    fm_apply_profile(&g_app);

    if (g_app.mode == MODE_SAVED && g_app.count > 0)
    {
        fm_tune_to(&g_app, g_app.freq_list[0]);
    }
    else if (g_app.mode == MODE_SCANNED && !no_scan)
    {
        fm_scan(&g_app, scan_poll, &g_app);
    }
    else
    {
        fm_tune_to(&g_app, g_app.freq);
    }

    /* Screenshot fixtures (no hardware needed): main | scan | entry | menu */
    if (demo != NULL)
    {
        g_app.radio.if_counter = 42;
        g_app.radio.level = 12;
        g_app.radio.stereo = 1;
        g_app.stereo_show = 1;
        if (strcmp(demo, "scan") == 0)
        {
            g_app.scan_active = 1;
            g_app.scan_found = 5;
            g_app.scan_progress = 0.62f;
            g_app.freq = 101.30;
        }
        else if (strcmp(demo, "entry") == 0)
        {
            g_app.entering = 1;
            strcpy(g_app.entry, "103.");
        }
        else if (strcmp(demo, "menu") == 0)
        {
            g_app.menu_on = 1;
            g_app.menu_sel = 0;
        }
        else if (strcmp(demo, "weak") == 0)
        {
            g_app.radio.level = 5;
            g_app.radio.stereo = 0;
            g_app.stereo_show = 0;
        }
    }

    if (shot != NULL)
    {
        ui_draw(&g_panel, &g_app);
        ui_dump_ppm(&g_panel, shot);
        app_shutdown();
        return 0;
    }

    double last_poll = 0;
    while (!g_exit && !g_keys.exit_requested)
    {
        keys_poll(&g_keys, &g_app, 0);
        fm_refresh_toast(&g_app);

        /* Deferred tuning intelligence: auto image side + IF-counter AFC. */
        service_tuning(&last_poll);

        /* Fast status polling right after a retune (the PLL locks in a few
         * ms), slow polling when idle.  No I2C traffic happens in ui_draw. */
        double now = fm_now_ms();
        double interval = (now - g_app.tune_ms < 900.0) ? 35.0 : 180.0;
        if (now - last_poll >= interval)
        {
            last_poll = now;
            if (tea5767_update(&g_app.radio) == 0)
                fm_status_update(&g_app);
        }
        ui_draw(&g_panel, &g_app);
        usleep(4000);
    }

    app_shutdown();
    return 0;
}
