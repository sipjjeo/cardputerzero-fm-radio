/*
 * radio.h - FM radio application state, station lists, presets, RX profiles.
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

#define FM_MENU_ITEMS      9
#define FM_MENU_VISIBLE    8

enum { MODE_SCANNED = 0, MODE_SAVED = 1 };

/* Reception profiles.
 *   HIFI  - strong local stations: stereo, no high cut, no soft mute
 *   AUTO  - signal-following noise reduction done inside the TEA5767 itself:
 *           SNC smoothly blends stereo towards mono as the signal falls,
 *           HCC reduces high-frequency hiss on weak signals, SMUTE fades
 *           audio smoothly (no clicks) on very weak / mistuned signals.
 *           The chip interpolates these in its analogue path, so there is
 *           no hard stereo/mono switch and no register-jumping artefacts.
 *   DX    - mono + SNC + HCC + SMUTE for distant / noisy reception
 *   CUSTOM - whatever the user toggled by hand in the SOUND menu          */
enum { FM_PROFILE_HIFI = 0, FM_PROFILE_AUTO = 1, FM_PROFILE_DX = 2, FM_PROFILE_CUSTOM = 3 };

/* Polled between tuning steps during scan/seek. Returns 1 to cancel. */
typedef int (*fm_poll_fn)(void *ctx);

typedef struct {
    tea5767_t radio;

    double freq;
    int mode;
    int muted;
    int forced_mono;

    /* last time the PLL was retuned; main loop polls the status quickly
     * right after a tune so the display does not lag behind the key press */
    double tune_ms;

    /* reception profile + SOUND menu state */
    int profile;
    int seek_ssl;        /* hardware search stop level 0..3 */
    int menu_on;
    int menu_sel;
    int menu_top;

    /* deep TEA5767 tuning */
    int hilo_mode;       /* 0 = LOW side, 1 = HIGH side, 2 = AUTO image check */
    int hilo_pending;    /* run the image-frequency probe after settle      */
    int afc_pending;     /* run the IF-counter centring after settle        */

    /* debounced on-screen STEREO/MONO indication (pilot leakage on this chip
     * makes the raw STEREO bit flicker on borderline signals) */
    int stereo_show;
    int stereo_cnt;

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

void   fm_tune_to(fm_app_t *app, double f);
void   fm_tune_by(fm_app_t *app, double step);
void   fm_retune(fm_app_t *app);
void   fm_next_prev(fm_app_t *app, int dir);
void   fm_cycle_mode(fm_app_t *app, fm_poll_fn poll, void *ctx);
void   fm_rescan(fm_app_t *app, fm_poll_fn poll, void *ctx);

void   fm_scan(fm_app_t *app, fm_poll_fn poll, void *ctx);
void   fm_seek(fm_app_t *app, int dir, fm_poll_fn poll, void *ctx);

void   fm_toggle_mute(fm_app_t *app);
void   fm_toggle_mono(fm_app_t *app);

/* Post-tune TEA5767 intelligence (called from the main loop once the chip
 * has settled): automatic high/low-side image check per AN10133 4.5 and
 * IF-counter centring (AFC). */
void   fm_auto_image_side(fm_app_t *app);
void   fm_afc_align(fm_app_t *app);

/* Update the debounced STEREO/MONO display state from the raw chip flag. */
void   fm_status_update(fm_app_t *app);

/* Reception profile / noise reduction (TEA5767 hardware bits) */
const char *fm_profile_name(int profile);
void   fm_apply_profile(fm_app_t *app);
void   fm_settings_load(fm_app_t *app);
void   fm_settings_save(fm_app_t *app);

/* SOUND menu */
void   fm_menu_open(fm_app_t *app);
void   fm_menu_close(fm_app_t *app);
void   fm_menu_move(fm_app_t *app, int dir);
void   fm_menu_change(fm_app_t *app, int dir);
void   fm_menu_item(const fm_app_t *app, int idx,
                    char *label, int llen, char *value, int vlen);

/* Manual frequency entry */
void   fm_entry_begin(fm_app_t *app, char first);
void   fm_entry_append(fm_app_t *app, char c);
void   fm_entry_backspace(fm_app_t *app);
void   fm_entry_cancel(fm_app_t *app);
void   fm_entry_confirm(fm_app_t *app);

/* Dispatch one pressed character while not in entry mode. */
void   fm_handle_char(fm_app_t *app, char c);

#endif /* FM_RADIO_H */
