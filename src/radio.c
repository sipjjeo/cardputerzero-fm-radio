/*
 * radio.c - station list, presets, scan/seek (hardware search), RX profiles,
 *           SOUND menu and settings persistence for the FM app.
 */
#include "radio.h"

#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static void cpy_name(char *dst, const char *src)
{
    strncpy(dst, src, FM_NAME_LEN);
    dst[FM_NAME_LEN] = '\0';
}

static const short min_signal_level  = 6;
static const short weak_stereo_level = 4;

static int is_candidate(short lvl, int stereo)
{
    return lvl >= min_signal_level || (stereo && lvl >= weak_stereo_level);
}

double fm_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

double fm_round2(double v)
{
    return round(v * 100.0) / 100.0;
}

int fm_same(double a, double b)
{
    return fabs(fm_round2(a) - fm_round2(b)) < 0.01;
}

double fm_clamp(double v)
{
    if (v < FM_BOTTOM) return FM_BOTTOM;
    if (v > FM_TOP)    return FM_TOP;
    return v;
}

void fm_init(fm_app_t *app, const char *stations_path)
{
    memset(app, 0, sizeof(*app));
    app->stations_path = stations_path;
    app->mode = MODE_SAVED;
    app->freq = FM_BOTTOM;
    app->profile = FM_PROFILE_AUTO;   /* signal-following NR by default */
    app->seek_ssl = 0;
    app->hilo_mode = 2;               /* automatic image-side choice        */
}

void fm_toast(fm_app_t *app, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(app->toast, sizeof(app->toast), fmt, ap);
    va_end(ap);
    app->toast_on = 1;
    app->toast_start = fm_now_ms();
}

void fm_refresh_toast(fm_app_t *app)
{
    if (app->toast_on && fm_now_ms() - app->toast_start >= FM_TOAST_MS)
        app->toast_on = 0;
}

/* ---- preset file ----------------------------------------------------- */

int fm_load_saved(fm_app_t *app, int show_err)
{
    app->saved_count = 0;
    FILE *f = fopen(app->stations_path, "r");
    if (f == NULL)
    {
        if (show_err) fm_toast(app, "RadioSta.txt missing");
        return 0;
    }

    char line[128];
    while (fgets(line, sizeof(line), f) != NULL && app->saved_count < FM_MAX_STATIONS)
    {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '#') continue;

        char *comma = strchr(p, ',');
        if (comma == NULL || comma == p) continue;
        *comma = '\0';
        char *name = comma + 1;
        while (*name == ' ') name++;

        double v = fm_round2(strtod(p, NULL));
        if (v < FM_BOTTOM || v > FM_TOP) continue;
        if (fm_find_saved(app, v) >= 0) continue;

        app->saved_freq[app->saved_count] = v;
        cpy_name(app->saved_name[app->saved_count], name);
        app->saved_count++;
    }
    fclose(f);

    if (app->saved_count == 0 && show_err)
        fm_toast(app, "No valid saved stations");
    return app->saved_count > 0;
}

int fm_write_saved(fm_app_t *app)
{
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.tmp", app->stations_path);

    FILE *f = fopen(tmp, "w");
    if (f == NULL) return 0;
    for (int i = 0; i < app->saved_count; i++)
        fprintf(f, "%.2f,%s\n", app->saved_freq[i], app->saved_name[i]);
    fclose(f);

    if (rename(tmp, app->stations_path) != 0)
        return 0;
    return 1;
}

int fm_find_saved(const fm_app_t *app, double target)
{
    for (int i = 0; i < app->saved_count; i++)
        if (fm_same(app->saved_freq[i], target)) return i;
    return -1;
}

int fm_find_nav(const fm_app_t *app, double target)
{
    for (int i = 0; i < app->count; i++)
        if (fm_same(app->freq_list[i], target)) return i;
    return -1;
}

const char *fm_saved_name(const fm_app_t *app, double target)
{
    int i = fm_find_saved(app, target);
    return i >= 0 ? app->saved_name[i] : NULL;
}

void fm_copy_saved_to_nav(fm_app_t *app)
{
    app->count = app->saved_count;
    for (int i = 0; i < app->saved_count; i++)
    {
        app->freq_list[i] = app->saved_freq[i];
        app->level_list[i] = 0;
        cpy_name(app->name_list[i], app->saved_name[i]);
    }
}

void fm_save_current(fm_app_t *app)
{
    double v = fm_round2(fm_clamp(app->freq));
    if (fm_find_saved(app, v) >= 0) { fm_toast(app, "Already saved"); return; }
    if (app->saved_count >= FM_MAX_STATIONS) { fm_toast(app, "Save list full"); return; }

    char label[12];
    snprintf(label, sizeof(label), "%.2f", v);
    app->saved_freq[app->saved_count] = v;
    cpy_name(app->saved_name[app->saved_count], label);
    app->saved_count++;

    if (!fm_write_saved(app))
    {
        app->saved_count--;
        fm_toast(app, "Save failed");
        return;
    }
    if (app->mode == MODE_SAVED) fm_copy_saved_to_nav(app);
    fm_toast(app, "Saved %.2f", v);
}

void fm_delete_current(fm_app_t *app)
{
    double v = fm_round2(fm_clamp(app->freq));
    int si = fm_find_saved(app, v);
    if (si < 0) { fm_toast(app, "Not saved"); return; }

    int nav_before = fm_find_nav(app, v);
    double removed_f = app->saved_freq[si];
    char removed_n[FM_NAME_LEN + 1];
    cpy_name(removed_n, app->saved_name[si]);

    for (int i = si; i < app->saved_count - 1; i++)
    {
        app->saved_freq[i] = app->saved_freq[i + 1];
        cpy_name(app->saved_name[i], app->saved_name[i + 1]);
    }
    app->saved_count--;

    if (!fm_write_saved(app))
    {
        for (int i = app->saved_count; i > si; i--)
        {
            app->saved_freq[i] = app->saved_freq[i - 1];
            cpy_name(app->saved_name[i], app->saved_name[i - 1]);
        }
        app->saved_freq[si] = removed_f;
        cpy_name(app->saved_name[si], removed_n);
        app->saved_count++;
        fm_toast(app, "Delete failed");
        return;
    }

    if (app->mode == MODE_SAVED)
    {
        fm_copy_saved_to_nav(app);
        if (app->count > 0)
        {
            int ni = nav_before < 0 ? 0 : nav_before;
            if (ni >= app->count) ni = app->count - 1;
            fm_tune_to(app, app->freq_list[ni]);
        }
    }
    fm_toast(app, "Deleted %.2f", v);
}

/* ---- tuning ---------------------------------------------------------- */

void fm_tune_to(fm_app_t *app, double f)
{
    app->freq = fm_round2(fm_clamp(f));
    tea5767_set_frequency(&app->radio, app->freq);
    app->tune_ms = fm_now_ms();
    app->afc_pending = 1;
    app->hilo_pending = (app->hilo_mode == 2) ? 1 : 0;
}

void fm_tune_by(fm_app_t *app, double step)
{
    double f = fm_round2(app->freq + step);
    if (f > FM_TOP + 0.0005) f = FM_BOTTOM;
    if (f < FM_BOTTOM - 0.0005) f = FM_TOP;
    fm_tune_to(app, f);
}

void fm_retune(fm_app_t *app)
{
    fm_tune_to(app, app->freq);
}

void fm_next_prev(fm_app_t *app, int dir)
{
    if (app->count <= 0) { fm_toast(app, "No station list"); return; }
    int idx = fm_find_nav(app, app->freq);
    if (idx < 0) idx = (dir > 0) ? app->count - 1 : 0;
    idx = (idx + dir + app->count) % app->count;
    fm_tune_to(app, app->freq_list[idx]);
}

static void settle(fm_app_t *app, fm_poll_fn poll, void *ctx)
{
    fm_poll_fn p = poll ? poll : app->poll;
    void *c = poll ? ctx : app->poll_ctx;
    double t0 = fm_now_ms();
    while (fm_now_ms() - t0 < FM_SCAN_SETTLE_MS)
    {
        if (p != NULL && p(c)) { app->cancelled = 1; return; }
        usleep(5000);
    }
}

void fm_scan(fm_app_t *app, fm_poll_fn poll, void *ctx)
{
    double cand_f[FM_MAX_STATIONS];
    short  cand_l[FM_MAX_STATIONS];
    int n = 0;

    app->scan_active = 1;
    app->scan_found = 0;
    app->scan_progress = 0;
    app->cancelled = 0;

    tea5767_set_muted(&app->radio, 1);

    double f = FM_BOTTOM;
    while (f <= FM_TOP + 0.0005 && n < FM_MAX_STATIONS)
    {
        fm_tune_to(app, f);
        settle(app, poll, ctx);
        if (app->cancelled) break;

        tea5767_update(&app->radio);
        short lvl = app->radio.level;
        if (is_candidate(lvl, app->radio.stereo))
        {
            cand_f[n] = app->freq;
            cand_l[n] = lvl;
            n++;
        }
        app->scan_found = n;
        app->scan_progress = (float)((f - FM_BOTTOM) / (FM_TOP - FM_BOTTOM));
        f += FM_STEP;
    }

    app->scan_active = 0;
    app->count = 0;
    for (int i = 0; i < n; i++)
    {
        if (app->count > 0 && cand_f[i] - app->freq_list[app->count - 1] <= 0.26)
        {
            if (cand_l[i] > app->level_list[app->count - 1])
            {
                app->freq_list[app->count - 1] = cand_f[i];
                app->level_list[app->count - 1] = cand_l[i];
            }
        }
        else
        {
            app->freq_list[app->count] = cand_f[i];
            app->level_list[app->count] = cand_l[i];
            app->name_list[app->count][0] = '\0';
            app->count++;
        }
    }

    tea5767_set_muted(&app->radio, app->muted);
    app->scan_progress = 1.0f;

    if (app->cancelled)
        fm_toast(app, "Scan stopped");
    else if (app->count > 0)
    {
        fm_tune_to(app, app->freq_list[0]);
        fm_toast(app, "Found %d stations", app->count);
    }
    else
    {
        fm_tune_to(app, FM_BOTTOM);
        fm_toast(app, "No stations found");
    }
}

static void add_scanned(fm_app_t *app, double f, short lvl)
{
    if (fm_find_nav(app, f) >= 0) return;
    if (app->count >= FM_MAX_STATIONS) return;
    int pos = 0;
    while (pos < app->count && app->freq_list[pos] < f) pos++;
    for (int i = app->count; i > pos; i--)
    {
        app->freq_list[i] = app->freq_list[i - 1];
        app->level_list[i] = app->level_list[i - 1];
        cpy_name(app->name_list[i], app->name_list[i - 1]);
    }
    app->freq_list[pos] = fm_round2(f);
    app->level_list[pos] = lvl;
    app->name_list[pos][0] = '\0';
    app->count++;
}

/* Hardware search: the TEA5767 sweeps the band itself (SM bit) instead of
 * the host stepping 0.1 MHz with a 110 ms settle per step.  Typically a few
 * hundred ms per station and no host timing jitter. */
void fm_seek(fm_app_t *app, int dir, fm_poll_fn poll, void *ctx)
{
    if (app->scan_active) return;
    if (app->radio.fd < 0) { fm_toast(app, "No tuner"); return; }

    double start = app->freq;
    int found = 0, wrapped = 0;
    double found_f = start;
    short found_l = 0;

    fm_poll_fn p = poll ? poll : app->poll;
    void *pc = poll ? ctx : app->poll_ctx;

    fm_toast(app, dir > 0 ? "SEEKING >>" : "SEEKING <<");
    tea5767_set_muted(&app->radio, 1);

    for (int attempt = 0; attempt < 4 && !found; attempt++)
    {
        int res = tea5767_search(&app->radio, dir > 0, app->seek_ssl, p, pc);
        if (res < 0) { app->cancelled = 1; break; }
        if (res == 0)
        {
            /* Band limit: wrap around once and keep going */
            if (wrapped) break;
            wrapped = 1;
            fm_tune_to(app, dir > 0 ? FM_BOTTOM : FM_TOP);
            usleep(15 * 1000);
            continue;
        }
        double f = fm_round2(app->radio.tuned_frequency);
        if (f < FM_BOTTOM - 0.05 || f > FM_TOP + 0.05)
        {
            if (wrapped) break;
            wrapped = 1;
            fm_tune_to(app, dir > 0 ? FM_BOTTOM : FM_TOP);
            usleep(15 * 1000);
            continue;
        }
        if (f < FM_BOTTOM) f = FM_BOTTOM;
        if (f > FM_TOP) f = FM_TOP;
        found = 1;
        found_f = f;
        found_l = (short)app->radio.level;
    }

    tea5767_set_muted(&app->radio, app->muted);
    if (found)
    {
        fm_tune_to(app, found_f);
        if (app->mode == MODE_SCANNED) add_scanned(app, found_f, found_l);
        fm_toast(app, "Found %.2f", found_f);
    }
    else
    {
        fm_tune_to(app, start);
        fm_toast(app, app->cancelled ? "Seek stopped" : "No station found");
    }
    app->cancelled = 0;
}

void fm_cycle_mode(fm_app_t *app, fm_poll_fn poll, void *ctx)
{
    if (app->mode == MODE_SCANNED)
    {
        app->mode = MODE_SAVED;
        if (fm_load_saved(app, 1))
        {
            fm_copy_saved_to_nav(app);
            if (app->count > 0) fm_tune_to(app, app->freq_list[0]);
        }
        else app->count = 0;
    }
    else
    {
        app->mode = MODE_SCANNED;
        fm_scan(app, poll, ctx);
    }
}

void fm_rescan(fm_app_t *app, fm_poll_fn poll, void *ctx)
{
    if (app->mode == MODE_SCANNED) { fm_scan(app, poll, ctx); return; }
    fm_load_saved(app, 1);
    fm_copy_saved_to_nav(app);
    if (app->count > 0) fm_tune_to(app, app->freq_list[0]);
    fm_toast(app, "Loaded %d stations", app->count);
}

void fm_toggle_mute(fm_app_t *app)
{
    app->muted = !app->muted;
    app->radio.muted = app->muted;
    tea5767_apply(&app->radio);
    fm_toast(app, app->muted ? "Muted" : "Audio on");
}

void fm_toggle_mono(fm_app_t *app)
{
    app->profile = FM_PROFILE_CUSTOM;
    app->radio.forced_mono = !app->radio.forced_mono;
    app->forced_mono = app->radio.forced_mono;
    if (app->forced_mono) app->stereo_show = 0;
    tea5767_apply(&app->radio);
    fm_settings_save(app);
    fm_toast(app, app->forced_mono ? "Forced mono" : "Stereo allowed");
}

/* ---- reception profiles ---------------------------------------------- */

const char *fm_profile_name(int profile)
{
    switch (profile)
    {
    case FM_PROFILE_HIFI: return "HIFI";
    case FM_PROFILE_AUTO: return "AUTO";
    case FM_PROFILE_DX:   return "DX";
    default:              return "CUSTOM";
    }
}

/* Apply the register bits of the current profile to the TEA5767.
 * The AUTO profile does not switch anything at run time: SNC, HCC and
 * SMUTE are signal-following features inside the chip (analogue blending,
 * level-dependent high cut, smooth soft mute), so the chip itself tracks
 * the signal without host-side register writes or hard mono cuts. */
void fm_apply_profile(fm_app_t *app)
{
    tea5767_t *r = &app->radio;
    switch (app->profile)
    {
    case FM_PROFILE_HIFI:
        r->forced_mono = 0; r->soft_mute = 0; r->hcc = 0; r->snc = 1;
        break;
    case FM_PROFILE_AUTO:
        r->forced_mono = 0; r->soft_mute = 1; r->hcc = 1; r->snc = 1;
        break;
    case FM_PROFILE_DX:
        r->forced_mono = 1; r->soft_mute = 1; r->hcc = 1; r->snc = 1;
        break;
    default:
        break;  /* CUSTOM keeps the user's bits */
    }
    app->forced_mono = r->forced_mono;
    app->muted = r->muted;
    if (app->forced_mono) app->stereo_show = 0;
    tea5767_apply(r);
    app->tune_ms = fm_now_ms();
    app->afc_pending = 1;
    app->hilo_pending = (app->hilo_mode == 2) ? 1 : 0;
}

static void settings_path(const fm_app_t *app, char *out, size_t n)
{
    const char *sp = app->stations_path != NULL ? app->stations_path : "";
    const char *slash = strrchr(sp, '/');
    if (slash != NULL)
        snprintf(out, n, "%.*s/fmradio.cfg", (int)(slash - sp), sp);
    else
        snprintf(out, n, "fmradio.cfg");
}

void fm_settings_save(fm_app_t *app)
{
    char p[300];
    settings_path(app, p, sizeof(p));
    FILE *f = fopen(p, "w");
    if (f == NULL) return;
    fprintf(f, "profile=%d\nforced_mono=%d\nsoft_mute=%d\nhcc=%d\nsnc=%d\n"
               "de75=%d\nhigh_side=%d\nstandby=%d\nseek_level=%d\nhilo_mode=%d\n",
            app->profile, app->radio.forced_mono, app->radio.soft_mute,
            app->radio.hcc, app->radio.snc, app->radio.de75,
            app->radio.high_side, app->radio.standby, app->seek_ssl,
            app->hilo_mode);
    fclose(f);
}

void fm_settings_load(fm_app_t *app)
{
    char p[300];
    settings_path(app, p, sizeof(p));
    FILE *f = fopen(p, "r");
    if (f == NULL) return;
    char line[64];
    int v;
    int have_hilo = 0;
    while (fgets(line, sizeof(line), f) != NULL)
    {
        if (sscanf(line, "profile=%d", &v) == 1 && v >= 0 && v <= 3) app->profile = v;
        else if (sscanf(line, "forced_mono=%d", &v) == 1) app->radio.forced_mono = v != 0;
        else if (sscanf(line, "soft_mute=%d", &v) == 1) app->radio.soft_mute = v != 0;
        else if (sscanf(line, "hcc=%d", &v) == 1) app->radio.hcc = v != 0;
        else if (sscanf(line, "snc=%d", &v) == 1) app->radio.snc = v != 0;
        else if (sscanf(line, "de75=%d", &v) == 1) app->radio.de75 = v != 0;
        else if (sscanf(line, "high_side=%d", &v) == 1) app->radio.high_side = v != 0;
        else if (sscanf(line, "standby=%d", &v) == 1) app->radio.standby = v != 0;
        else if (sscanf(line, "seek_level=%d", &v) == 1 && v >= 0 && v <= 3) app->seek_ssl = v;
        else if (sscanf(line, "hilo_mode=%d", &v) == 1 && v >= 0 && v <= 2) { app->hilo_mode = v; have_hilo = 1; }
    }
    fclose(f);
    /* older fmradio.cfg files only have high_side=: keep that manual choice */
    if (!have_hilo) app->hilo_mode = app->radio.high_side ? 1 : 0;
}

/* ---- deep TEA5767 tuning helpers ------------------------------------- */

static int probe_level(fm_app_t *app, double mhz)
{
    tea5767_t *r = &app->radio;
    if (tea5767_set_frequency(r, mhz) != 0)
        return -1;
    usleep(32 * 1000);               /* PLL lock + level ADC settling */
    if (tea5767_update(r) != 0)
        return -1;
    return (int)r->level;
}

/* AN10133 section 4.5 "High/Low side issues": a strong neighbour 450 kHz
 * away from the wanted station sits exactly on the image frequency of one
 * of the two LO injection sides.  Measure the RF level at f+450 kHz and
 * f-450 kHz and keep the side whose image slot is quieter:
 *   level(f+450) < level(f-450)  -> high side injection (HLSI = 1)
 *   otherwise                    -> low side injection  (HLSI = 0)
 * The measurement is done while muted, then the chip is retuned to the
 * nominal station frequency with the chosen side. */
void fm_auto_image_side(fm_app_t *app)
{
    tea5767_t *r = &app->radio;
    if (r->fd < 0 || app->hilo_mode != 2 || app->scan_active)
        return;

    double f = app->freq;
    int was_muted = r->muted;
    if (!was_muted) tea5767_set_muted(r, 1);

    int lvl_hi, lvl_lo;
    if (f + 0.45 <= FM_TOP + 0.05)
        lvl_hi = probe_level(app, f + 0.45);
    else
        lvl_hi = 0;                  /* image slot above 108 MHz: empty */
    if (f - 0.45 >= FM_BOTTOM - 0.05)
        lvl_lo = probe_level(app, f - 0.45);
    else
        lvl_lo = 0;                  /* image slot below 87.5 MHz: empty */

    if (lvl_hi >= 0 && lvl_lo >= 0)
    {
        if (lvl_hi + 1 < lvl_lo)      r->high_side = 1;
        else if (lvl_lo + 1 < lvl_hi) r->high_side = 0;
        /* otherwise keep the current side: equal levels are not worth a flip */
    }

    /* back to the station, recomputing the PLL for the chosen side */
    tea5767_set_frequency(r, f);
    usleep(20 * 1000);
    if (!was_muted)
        tea5767_set_muted(r, 0);
    r->tuned_frequency = f;
}

/* IF-counter centring (digital AFC).  The TEA5767's 7-bit IF counter has a
 * resolution of 4096 Hz with the 32.768 kHz crystal; the limiter IF is
 * 225 kHz, so a correctly centred station reads ~55 (0x37).  A frequency
 * error of d Hz between our PLL and the station's carrier shows up directly
 * as d/4096 counts of IF error.  Shift the PLL by whole counts (8.192 kHz
 * each) to pull the carrier back to the centre of the IF filter: this is
 * what removes the small-plane "detuned" hiss/distortion when the station
 * is not exactly on a 100 kHz grid point or the crystal is a few ppm off. */
void fm_afc_align(fm_app_t *app)
{
    tea5767_t *r = &app->radio;
    if (r->fd < 0 || app->scan_active)
        return;
    if (tea5767_measure_if(r, 30) != 0)
        return;
    if (r->level < 4)
        return;                       /* too weak for a trustworthy IF count */

    int ifc = (int)r->if_counter;
    if (ifc < 0x20 || ifc > 0x50)
        return;                       /* no usable IF (unlocked / noise)   */

    int delta = ifc - 55;             /* + = IF too high = tuned too high (high side) */
    if (delta > 12) delta = 12;
    if (delta < -12) delta = -12;
    if (delta == 0)
        return;

    double step_hz = (r->use_32k ? 32768.0 : 50000.0) / 4.0;
    double err_hz  = (double)delta * (r->use_32k ? 4096.0 : 4062.5);
    int steps = (int)llround(err_hz / step_hz);
    if (steps > 3) steps = 3;
    if (steps < -3) steps = -3;
    if (steps == 0)
        return;

    int dir = r->high_side ? -1 : 1;
    if (tea5767_nudge_pll(r, dir * steps) != 0)
        return;
    r->tuned_frequency = app->freq;   /* the on-screen station stays nominal */
    tea5767_measure_if(r, 30);        /* refresh IF/level/stereo read-out    */
}

/* Debounce the STEREO/MONO display flag: the TEA5767 pilot detector leaks
 * (AN10133 3.6.2), so the raw STEREO bit chatters on borderline signals.
 * Go to STEREO after 3 consistent reads, back to MONO after 4. */
void fm_status_update(fm_app_t *app)
{
    int raw = app->radio.stereo ? 1 : 0;
    if (app->radio.forced_mono)
    {
        app->stereo_show = 0;
        app->stereo_cnt = 0;
        return;
    }
    if (raw == app->stereo_show)
    {
        app->stereo_cnt = 0;
        return;
    }
    app->stereo_cnt++;
    if (app->stereo_cnt >= (raw ? 3 : 4))
    {
        app->stereo_show = raw;
        app->stereo_cnt = 0;
    }
}

/* ---- SOUND menu ------------------------------------------------------- */

void fm_menu_open(fm_app_t *app)
{
    if (app->entering) return;
    app->menu_on = 1;
}

void fm_menu_close(fm_app_t *app)
{
    app->menu_on = 0;
}

void fm_menu_move(fm_app_t *app, int dir)
{
    int n = FM_MENU_ITEMS;
    app->menu_sel = (app->menu_sel + dir + n) % n;
}

static void mark_custom(fm_app_t *app)
{
    if (app->profile != FM_PROFILE_CUSTOM) app->profile = FM_PROFILE_CUSTOM;
}

void fm_menu_change(fm_app_t *app, int dir)
{
    tea5767_t *r = &app->radio;
    int apply = 0, retune = 0;

    switch (app->menu_sel)
    {
    case 0: /* RECEPTION */
        app->profile = (app->profile + (dir >= 0 ? 1 : 3)) % 4;
        fm_apply_profile(app);
        fm_settings_save(app);
        return;
    case 1: mark_custom(app); r->forced_mono = !r->forced_mono; apply = 1; break;
    case 2: mark_custom(app); r->soft_mute = !r->soft_mute; apply = 1; break;
    case 3: mark_custom(app); r->hcc = !r->hcc; apply = 1; break;
    case 4: mark_custom(app); r->snc = !r->snc; apply = 1; break;
    case 5: mark_custom(app); r->de75 = !r->de75; apply = 1; break;
    case 6:
        mark_custom(app);
        app->hilo_mode = (app->hilo_mode + (dir >= 0 ? 1 : 2)) % 3;
        if (app->hilo_mode != 2) r->high_side = (app->hilo_mode == 1) ? 1 : 0;
        retune = 1;
        break;
    case 7: mark_custom(app); r->standby = !r->standby; apply = 1; break;
    case 8: app->seek_ssl = (app->seek_ssl + (dir >= 0 ? 1 : 3)) % 4; break;
    default: return;
    }

    if (retune) fm_tune_to(app, app->freq);
    else if (apply) tea5767_apply(r);
    app->forced_mono = r->forced_mono;
    app->muted = r->muted;
    fm_settings_save(app);
}

void fm_menu_item(const fm_app_t *app, int idx,
                  char *label, int llen, char *value, int vlen)
{
    const tea5767_t *r = &app->radio;
    static const char *const seek_names[4] = { "LOW 5", "MID 7", "HIGH 10", "MAX 13" };

    label[0] = '\0';
    value[0] = '\0';
    switch (idx)
    {
    case 0: snprintf(label, llen, "RECEPTION");  snprintf(value, vlen, "%s", fm_profile_name(app->profile)); break;
    case 1: snprintf(label, llen, "FORCED MONO"); snprintf(value, vlen, "%s", r->forced_mono ? "ON" : "OFF"); break;
    case 2: snprintf(label, llen, "SOFT MUTE");  snprintf(value, vlen, "%s", r->soft_mute ? "ON" : "OFF"); break;
    case 3: snprintf(label, llen, "HIGH CUT HCC"); snprintf(value, vlen, "%s", r->hcc ? "ON" : "OFF"); break;
    case 4: snprintf(label, llen, "STEREO NR SNC"); snprintf(value, vlen, "%s", r->snc ? "ON" : "OFF"); break;
    case 5: snprintf(label, llen, "DE-EMPHASIS"); snprintf(value, vlen, "%s", r->de75 ? "75us" : "50us"); break;
    case 6:
    {
        static const char *const hilo_names[3] = { "LOW", "HIGH", "AUTO" };
        snprintf(label, llen, "IMAGE SIDE");
        snprintf(value, vlen, "%s", hilo_names[app->hilo_mode % 3]);
        break;
    }
    case 7: snprintf(label, llen, "STANDBY");    snprintf(value, vlen, "%s", r->standby ? "ON" : "OFF"); break;
    case 8: snprintf(label, llen, "SEEK LEVEL"); snprintf(value, vlen, "%s", seek_names[app->seek_ssl & 3]); break;
    default: break;
    }
}

/* ---- manual entry ----------------------------------------------------- */

void fm_entry_begin(fm_app_t *app, char first)
{
    app->entering = 1;
    app->entry[0] = '\0';
    fm_entry_append(app, first);
}

void fm_entry_append(fm_app_t *app, char c)
{
    if (c == '.')
    {
        if (strchr(app->entry, '.') != NULL) return;
        if (app->entry[0] == '\0') { strcpy(app->entry, "0"); }
    }
    if (strlen(app->entry) >= 6) return;
    size_t len = strlen(app->entry);
    app->entry[len] = c;
    app->entry[len + 1] = '\0';
}

void fm_entry_backspace(fm_app_t *app)
{
    size_t len = strlen(app->entry);
    if (len == 0) { app->entering = 0; return; }
    app->entry[len - 1] = '\0';
}

void fm_entry_cancel(fm_app_t *app)
{
    app->entering = 0;
    app->entry[0] = '\0';
}

void fm_entry_confirm(fm_app_t *app)
{
    if (app->entry[0] == '\0') { fm_entry_cancel(app); return; }
    double v = fm_round2(strtod(app->entry, NULL));
    if (v < FM_BOTTOM || v > FM_TOP) { fm_toast(app, "Out of band"); return; }
    fm_entry_cancel(app);
    fm_tune_to(app, v);
}

void fm_handle_char(fm_app_t *app, char c)
{
    if (app->menu_on)
    {
        if (c == 'o' || c == 'O') fm_menu_close(app);
        else if (c == '-' || c == '.') fm_menu_change(app, -1);
        else if (c == '+' || c == ';' || c == '=') fm_menu_change(app, +1);
        return;
    }
    switch (c)
    {
    case 'o': fm_menu_open(app); return;
    case 'c': fm_cycle_mode(app, NULL, NULL); return;
    case 'm': fm_toggle_mute(app); return;
    case 'f': fm_toggle_mono(app); return;
    case 'd': fm_save_current(app); return;
    case 'x': fm_delete_current(app); return;
    case '/': fm_next_prev(app, +1); return;
    case ',': fm_next_prev(app, -1); return;
    case ']': fm_seek(app, +1, NULL, NULL); return;
    case '[': fm_seek(app, -1, NULL, NULL); return;
    case 's': fm_rescan(app, NULL, NULL); return;
    case '.': fm_tune_by(app, -FM_FINE_STEP); return;
    case ';': fm_tune_by(app, +FM_FINE_STEP); return;
    case '`': return;
    default: break;
    }
    if (c >= '0' && c <= '9') { fm_entry_begin(app, c); return; }
    if (c == '-') { fm_entry_begin(app, '.'); return; }
}
