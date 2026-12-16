/*
 * keys.h - TCA8418 evdev input for the FM radio app.
 */
#ifndef FM_KEYS_H
#define FM_KEYS_H

#include "radio.h"

typedef struct {
    int  fd;
    int  esc_down;
    double esc_time;
    int  exit_requested;
    int  shift_host;
    int  sym_host;
} fm_keys_t;

int  keys_open(fm_keys_t *k, const char *dev);
void keys_close(fm_keys_t *k);

/* Drain pending evdev events and dispatch to the app.
 * `poll_only` cancels the current scan/seek on DEL but runs no actions. */
void keys_poll(fm_keys_t *k, fm_app_t *app, int poll_only);

#endif /* FM_KEYS_H */
