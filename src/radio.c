/*
 * radio.c - station list, preset file and scan/seek logic for the FM app.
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
        app->saved_name[app->saved_count][FM_NAME_LEN] = '\0';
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
        app->name_list[i][FM_NAME_LEN] = '\0';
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
    app->saved_name[app->saved_count][FM_NAME_LEN] = '\0';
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
    removed_n[FM_NAME_LEN] = '\0';

    for (int i = si; i < app->saved_count - 1; i++)
    {
        app->saved_freq[i] = app->saved_freq[i + 1];
        cpy_name(app->saved_name[i], app->saved_name[i + 1]);
        app->saved_name[i][FM_NAME_LEN] = '\0';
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
            app->freq = app->freq_list[ni];
            tea5767_set_frequency(&app->radio, app->freq);
        }
    }
    fm_toast(app, "Deleted %.2f", v);
}

/* ---- tuning ---------------------------------------------------------- */

void fm_tune_by(fm_app_t *app, double step)
{
    app->freq = fm_round2(app->freq + step);
    if (app->freq > FM_TOP + 0.0005) app->freq = FM_BOTTOM;
    if (app->freq < FM_BOTTOM - 0.0005) app->freq = FM_TOP;
    tea5767_set_frequency(&app->radio, app->freq);
}

void fm_retune(fm_app_t *app)
{
    app->freq = fm_round2(fm_clamp(app->freq));
    tea5767_set_frequency(&app->radio, app->freq);
}

void fm_next_prev(fm_app_t *app, int dir)
{
    if (app->count <= 0) { fm_toast(app, "No station list"); return; }
    int idx = fm_find_nav(app, app->freq);
    if (idx < 0) idx = (dir > 0) ? app->count - 1 : 0;
    idx = (idx + dir + app->count) % app->count;
    app->freq = app->freq_list[idx];
    tea5767_set_frequency(&app->radio, app->freq);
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
        app->freq = fm_round2(f);
        tea5767_set_frequency(&app->radio, app->freq);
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
        app->freq = app->freq_list[0];
        tea5767_set_frequency(&app->radio, app->freq);
        fm_toast(app, "Found %d stations", app->count);
    }
    else
    {
        app->freq = FM_BOTTOM;
        tea5767_set_frequency(&app->radio, app->freq);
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
        app->name_list[i][FM_NAME_LEN] = '\0';
    }
    app->freq_list[pos] = fm_round2(f);
    app->level_list[pos] = lvl;
    app->name_list[pos][0] = '\0';
    app->count++;
}

void fm_seek(fm_app_t *app, int dir, fm_poll_fn poll, void *ctx)
{
    if (app->scan_active) return;
    double f = app->freq;
    int found = 0;
    double found_f = f;
    short found_l = 0;

    tea5767_set_muted(&app->radio, 1);
    fm_toast(app, dir > 0 ? "SEEKING >>" : "SEEKING <<");

    int max_steps = (int)round((FM_TOP - FM_BOTTOM) / FM_STEP) + 1;
    for (int step = 0; step < max_steps; step++)
    {
        f = fm_round2(f + dir * FM_STEP);
        if (f > FM_TOP + 0.0005 || f < FM_BOTTOM - 0.0005) break;
        app->freq = f;
        tea5767_set_frequency(&app->radio, f);
        settle(app, poll, ctx);
        if (app->cancelled) break;

        tea5767_update(&app->radio);
        if (is_candidate(app->radio.level, app->radio.stereo))
        {
            usleep(25000);
            {
                fm_poll_fn p = poll ? poll : app->poll;
                void *c = poll ? ctx : app->poll_ctx;
                if (p != NULL && p(c)) { app->cancelled = 1; break; }
            }
            tea5767_update(&app->radio);
            if (is_candidate(app->radio.level, app->radio.stereo))
            {
                found = 1;
                found_f = f;
                found_l = app->radio.level;
                break;
            }
        }
    }

    tea5767_set_muted(&app->radio, app->muted);
    if (found)
    {
        app->freq = found_f;
        tea5767_set_frequency(&app->radio, app->freq);
        if (app->mode == MODE_SCANNED) add_scanned(app, found_f, found_l);
        fm_toast(app, "Found %.2f", found_f);
    }
    else if (app->cancelled)
        fm_toast(app, "Seek stopped");
    else
        fm_toast(app, "No station found");
}

void fm_cycle_mode(fm_app_t *app, fm_poll_fn poll, void *ctx)
{
    if (app->mode == MODE_SCANNED)
    {
        app->mode = MODE_SAVED;
        if (fm_load_saved(app, 1))
        {
            fm_copy_saved_to_nav(app);
            if (app->count > 0)
            {
                app->freq = app->freq_list[0];
                tea5767_set_frequency(&app->radio, app->freq);
            }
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
    if (app->count > 0)
    {
        app->freq = app->freq_list[0];
        fm_retune(app);
    }
    fm_toast(app, "Loaded %d stations", app->count);
}

void fm_toggle_mute(fm_app_t *app)
{
    app->muted = !app->muted;
    tea5767_set_muted(&app->radio, app->muted);
    fm_toast(app, app->muted ? "Muted" : "Audio on");
}

void fm_toggle_mono(fm_app_t *app)
{
    app->forced_mono = !app->forced_mono;
    tea5767_set_forced_mono(&app->radio, app->forced_mono);
    fm_toast(app, app->forced_mono ? "Forced mono" : "Stereo allowed");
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
    app->freq = v;
    tea5767_set_frequency(&app->radio, app->freq);
}

void fm_handle_char(fm_app_t *app, char c)
{
    switch (c)
    {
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
