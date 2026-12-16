/*
 * radio.h - FM radio application state, station lists and preset storage.
 */
#ifndef FM_RADIO_H
#define FM_RADIO_H

#include "tea5767.h"

#define FM_MAX_STATIONS    100
#define FM_NAME_LEN        20
#define FM_BOTTOM          87.50
#define FM_TOP             108.00
#define FM_STEP            0.10
#define FM_FINE_STEP       0.10
#define FM_SCAN_SETTLE_MS  110
#define FM_TOAST_MS        1800

enum { MODE_SCANNED = 0, MODE_SAVED = 1 };

/* Polled between tuning steps during scan/seek. Returns 1 to cancel. */
typedef int (*fm_poll_fn)(void *ctx);

typedef struct {
    tea5767_t radio;

    double freq;
    int mode;
    int muted;
    int forced_mono;

    int  entering;
    char entry[8];

    char toast[48];
    double toast_start;
    int  toast_on;

    double freq_list[FM_MAX_STATIONS];
    short  level_list[FM_MAX_STATIONS];
    char   name_list[FM_MAX_STATIONS][FM_NAME_LEN + 1];
    int    count;

    double saved_freq[FM_MAX_STATIONS];
    char   saved_name[FM_MAX_STATIONS][FM_NAME_LEN + 1];
    int    saved_count;

    int   scan_active;
    int   scan_found;
    float scan_progress;
    int   cancelled;

    const char *stations_path;
    fm_poll_fn poll;
    void       *poll_ctx;
} fm_app_t;

double fm_round2(double v);
int    fm_same(double a, double b);
double fm_clamp(double v);

void   fm_init(fm_app_t *app, const char *stations_path);
double fm_now_ms(void);

void   fm_toast(fm_app_t *app, const char *fmt, ...);
void   fm_refresh_toast(fm_app_t *app);

int    fm_load_saved(fm_app_t *app, int show_err);
int    fm_write_saved(fm_app_t *app);
int    fm_find_saved(const fm_app_t *app, double target);
int    fm_find_nav(const fm_app_t *app, double target);
const char *fm_saved_name(const fm_app_t *app, double target);

void   fm_copy_saved_to_nav(fm_app_t *app);
void   fm_save_current(fm_app_t *app);
void   fm_delete_current(fm_app_t *app);

void   fm_tune_by(fm_app_t *app, double step);
void   fm_retune(fm_app_t *app);
void   fm_next_prev(fm_app_t *app, int dir);
void   fm_cycle_mode(fm_app_t *app, fm_poll_fn poll, void *ctx);
void   fm_rescan(fm_app_t *app, fm_poll_fn poll, void *ctx);

void   fm_scan(fm_app_t *app, fm_poll_fn poll, void *ctx);
void   fm_seek(fm_app_t *app, int dir, fm_poll_fn poll, void *ctx);

void   fm_toggle_mute(fm_app_t *app);
void   fm_toggle_mono(fm_app_t *app);

/* Manual frequency entry */
void   fm_entry_begin(fm_app_t *app, char first);
void   fm_entry_append(fm_app_t *app, char c);
void   fm_entry_backspace(fm_app_t *app);
void   fm_entry_cancel(fm_app_t *app);
void   fm_entry_confirm(fm_app_t *app);

/* Dispatch one pressed character while not in entry mode. */
void   fm_handle_char(fm_app_t *app, char c);

#endif /* FM_RADIO_H */
