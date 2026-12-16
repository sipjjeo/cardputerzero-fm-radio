/*
 * ui.h - 320x170 framebuffer UI for the FM radio app (no LVGL, fbdev native).
 */
#ifndef FM_UI_H
#define FM_UI_H

#include "radio.h"

#define SCR_W 320
#define SCR_H 170

typedef struct {
    int  fd;
    void *map;
    int  w, h, bpp, stride, len;
    int  mem_mode;          /* no framebuffer: render to a shadow buffer  */
    unsigned char *mem;
} ui_panel_t;

int  ui_open(ui_panel_t *p, const char *fbdev);
void ui_close(ui_panel_t *p);

void ui_draw(ui_panel_t *p, fm_app_t *app);

/* Save the current panel as an RGB565 PPM (host --fb none screenshot). */
void ui_dump_ppm(ui_panel_t *p, const char *path);

#endif /* FM_UI_H */
