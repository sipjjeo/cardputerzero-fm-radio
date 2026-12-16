/*
 * ui.c - native framebuffer rendering for CardputerZero (320x170 RGB565).
 *
 * Design goals:
 *   - no flicker: every frame is composed in a shadow buffer and only the
 *     changed pixel spans are pushed to /dev/fbN
 *   - no I2C in the draw path: ui_draw() is pure rendering
 *   - fast text/rect primitives that write straight into the shadow buffer
 *   - a "hi-fi receiver" layout: big frequency, band scale with station
 *     markers, 16-segment S-meter, status flags and a SOUND menu page
 */
#include "ui.h"
#include "font8x16.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

/* ---- palette ---------------------------------------------------------- */

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

#define C_BG     rgb565(0x08, 0x0D, 0x18)
#define C_PANEL  rgb565(0x12, 0x1B, 0x2E)
#define C_PANEL2 rgb565(0x22, 0x30, 0x4E)
#define C_BORDER rgb565(0x2A, 0x3A, 0x5C)
#define C_TXT    rgb565(0xEE, 0xF3, 0xFA)
#define C_DIM    rgb565(0x8D, 0x9B, 0xB8)
#define C_FAINT  rgb565(0x4E, 0x5C, 0x78)
#define C_CYAN   rgb565(0x35, 0xD6, 0xE8)
#define C_AMBER  rgb565(0xFB, 0xBC, 0x4A)
#define C_GREEN  rgb565(0x3E, 0xDC, 0x97)
#define C_RED    rgb565(0xF8, 0x71, 0x71)
#define C_SLATE  rgb565(0x64, 0x74, 0x8B)

/* ---- panel discovery -------------------------------------------------- */

static const char *find_fb(void)
{
    static char name[64];
    const char *env = getenv("FM_FB");
    FILE *f;
    char line[256];
    int first = -1, want = -1, i;

    if (env != NULL && *env != '\0')
    {
        snprintf(name, sizeof(name), "%s", env);
        return name;
    }

    f = fopen("/proc/fb", "r");
    if (f != NULL)
    {
        while (fgets(line, sizeof(line), f) != NULL)
        {
            int idx;
            if (sscanf(line, "%d", &idx) != 1) continue;
            if (first < 0) first = idx;
            if (strstr(line, "st7789") != NULL || strstr(line, "mipi") != NULL ||
                strstr(line, "panel") != NULL || strstr(line, "dbid") != NULL)
            {
                want = idx;
                break;
            }
        }
        fclose(f);
    }

    if (want < 0)
    {
        for (i = 0; i < 4; i++)
        {
            struct fb_var_screeninfo vi;
            char probe[32];
            int fd;
            snprintf(probe, sizeof(probe), "/dev/fb%d", i);
            fd = open(probe, O_RDONLY);
            if (fd < 0) continue;
            if (ioctl(fd, FBIOGET_VSCREENINFO, &vi) == 0 &&
                vi.xres == SCR_W && vi.yres == SCR_H)
                want = i;
            close(fd);
            if (want >= 0) break;
        }
    }
    if (want < 0) want = first;
    if (want < 0) return NULL;

    snprintf(name, sizeof(name), "/dev/fb%d", want);
    return name;
}

int ui_open(ui_panel_t *p, const char *fbdev)
{
    memset(p, 0, sizeof(*p));
    p->fd = -1;
    p->mem_mode = 0;
    p->w = SCR_W; p->h = SCR_H; p->bpp = 16;
    p->stride = SCR_W * 2;
    p->len = p->stride * SCR_H;

    p->back  = calloc((size_t)SCR_W * SCR_H, sizeof(uint16_t));
    p->shown = calloc((size_t)SCR_W * SCR_H, sizeof(uint16_t));
    if (p->back == NULL || p->shown == NULL)
    {
        free(p->back); free(p->shown);
        p->back = p->shown = NULL;
        return -1;
    }

    if (fbdev != NULL && strcmp(fbdev, "none") == 0)
    {
        p->mem_mode = 1;
        p->mem = (unsigned char *)p->back;
        p->map = p->back;
        return 0;
    }

    const char *dev = (fbdev != NULL && *fbdev) ? fbdev : find_fb();
    if (dev == NULL) goto fail;

    p->fd = open(dev, O_RDWR);
    if (p->fd < 0) goto fail;

    struct fb_var_screeninfo vi;
    struct fb_fix_screeninfo fi;
    if (ioctl(p->fd, FBIOGET_VSCREENINFO, &vi) < 0 ||
        ioctl(p->fd, FBIOGET_FSCREENINFO, &fi) < 0)
        goto fail;
    p->w = (int)vi.xres;
    p->h = (int)vi.yres;
    p->bpp = (int)vi.bits_per_pixel;
    p->stride = (int)fi.line_length;
    p->len = (int)fi.smem_len;

    p->map = mmap(NULL, (size_t)p->len, PROT_READ | PROT_WRITE, MAP_SHARED, p->fd, 0);
    if (p->map == MAP_FAILED)
    {
        p->map = NULL;
        goto fail;
    }
    return 0;

fail:
    if (p->fd >= 0) close(p->fd);
    p->fd = -1;
    free(p->back); free(p->shown);
    p->back = p->shown = NULL;
    return -1;
}

void ui_close(ui_panel_t *p)
{
    if (p->map != NULL && !p->mem_mode) munmap(p->map, (size_t)p->len);
    if (p->fd >= 0) close(p->fd);
    free(p->back);
    free(p->shown);
    p->map = NULL; p->mem = NULL; p->back = NULL; p->shown = NULL; p->fd = -1;
}

/* ---- primitives (render into p->back, 320x170 RGB565) ----------------- */

static void fill_rect(ui_panel_t *p, int x, int y, int w, int h, uint16_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > p->w) w = p->w - x;
    if (y + h > p->h) h = p->h - y;
    if (w <= 0 || h <= 0) return;
    uint16_t *b = p->back;
    for (int j = y; j < y + h; j++)
    {
        uint16_t *row = b + (size_t)j * p->w + x;
        for (int i = 0; i < w; i++) row[i] = c;
    }
}

static void vline(ui_panel_t *p, int x, int y, int h, uint16_t c)
{
    fill_rect(p, x, y, 1, h, c);
}

static int text_w(const char *s, int scale)
{
    return (int)strlen(s) * 8 * scale;
}

static void draw_glyph(ui_panel_t *p, char ch, int x, int y, int scale, uint16_t fg)
{
    if (ch < 0x20 || ch > 0x7E) ch = ' ';
    const unsigned char *g = fm_font8x16[ch - 0x20];
    uint16_t *b = p->back;
    int w = p->w, h = p->h;
    for (int row = 0; row < 16; row++)
    {
        unsigned char bits = g[row];
        if (bits == 0) continue;
        int py = y + row * scale;
        for (int col = 0; col < 8; col++)
        {
            if (!(bits & (0x80 >> col))) continue;
            int px = x + col * scale;
            for (int sy = 0; sy < scale; sy++)
            {
                int yy = py + sy;
                if (yy < 0 || yy >= h) continue;
                uint16_t *dst = b + (size_t)yy * w;
                for (int sx = 0; sx < scale; sx++)
                {
                    int xx = px + sx;
                    if (xx >= 0 && xx < w) dst[xx] = fg;
                }
            }
        }
    }
}

static void draw_text(ui_panel_t *p, int x, int y, int scale, uint16_t fg, const char *s)
{
    int cx = x;
    for (const char *q = s; *q; q++)
    {
        draw_glyph(p, *q, cx, y, scale, fg);
        cx += 8 * scale;
    }
}

static void draw_text_center(ui_panel_t *p, int y, int scale, uint16_t fg, const char *s)
{
    draw_text(p, (p->w - text_w(s, scale)) / 2, y, scale, fg, s);
}

/* ---- presentation: copy only changed spans to the panel --------------- */

static void present(ui_panel_t *p)
{
    uint16_t *back = p->back;
    uint16_t *shown = p->shown;

    if (p->mem_mode)
    {
        memcpy(shown, back, (size_t)p->w * p->h * sizeof(uint16_t));
        return;
    }

    int rows = p->h < SCR_H ? p->h : SCR_H;
    int cols = p->w < SCR_W ? p->w : SCR_W;
    for (int y = 0; y < rows; y++)
    {
        const uint16_t *src = back + (size_t)y * SCR_W;
        uint16_t *dst = shown + (size_t)y * SCR_W;
        int x0 = 0;
        while (x0 < cols && src[x0] == dst[x0]) x0++;
        if (x0 == cols) continue;
        int x1 = cols - 1;
        while (x1 > x0 && src[x1] == dst[x1]) x1--;
        int n = x1 - x0 + 1;

        if (p->bpp == 16)
        {
            uint16_t *line = (uint16_t *)((unsigned char *)p->map + (size_t)y * p->stride) + x0;
            memcpy(line, src + x0, (size_t)n * 2);
        }
        else if (p->bpp == 32)
        {
            uint32_t *line = (uint32_t *)((unsigned char *)p->map + (size_t)y * p->stride) + x0;
            for (int i = 0; i < n; i++)
            {
                uint16_t c = src[x0 + i];
                uint8_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
                line[i] = ((uint32_t)(r << 3) << 16) | ((uint32_t)(g << 2) << 8) | (b << 3);
            }
        }
        memcpy(dst + x0, src + x0, (size_t)n * 2);
    }
}

/* ---- header / flags --------------------------------------------------- */

static void draw_header(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 0, p->w, 20, C_PANEL);
    fill_rect(p, 0, 20, p->w, 1, C_BORDER);

    fill_rect(p, 5, 2, 26, 16, C_CYAN);
    draw_text(p, 9, 2, 1, C_BG, "FM");

    uint16_t pc = app->profile == FM_PROFILE_HIFI ? C_CYAN :
                  app->profile == FM_PROFILE_AUTO ? C_GREEN :
                  app->profile == FM_PROFILE_DX   ? C_AMBER : C_DIM;
    draw_text(p, 37, 2, 1, pc, fm_profile_name(app->profile));

    /* active TEA5767 control bits: HCC / SNC / soft mute / de-emphasis */
    int x = 92;
    const struct { const char *t; int on; } flags[4] = {
        { "HCC", app->radio.hcc },
        { "SNC", app->radio.snc },
        { "SM",  app->radio.soft_mute },
        { app->radio.de75 ? "75u" : "50u", 1 },
    };
    for (int i = 0; i < 4; i++)
    {
        draw_text(p, x, 2, 1, flags[i].on ? C_CYAN : C_FAINT, flags[i].t);
        x += 8 * 3 + 3;
    }

    const char *chip;
    uint16_t col;
    if (app->muted)            { chip = "MUTE";   col = C_RED; }
    else if (app->radio.stereo){ chip = "STEREO"; col = C_GREEN; }
    else if (app->forced_mono) { chip = "MONO";   col = C_AMBER; }
    else                       { chip = "MONO";   col = C_SLATE; }

    int tw = text_w(chip, 1);
    int cw = tw + 10;
    int cx = p->w - 5 - cw;
    fill_rect(p, cx, 2, cw, 16, col);
    draw_text(p, cx + 5, 2, 1, C_BG, chip);
}

static void draw_frequency(ui_panel_t *p, fm_app_t *app)
{
    char buf[12];
    snprintf(buf, sizeof(buf), "%.2f", app->freq);

    const int scale = 3;
    int wf = text_w(buf, scale);
    int wu = text_w("MHz", 1);
    int gap = 7;
    int x0 = (p->w - (wf + gap + wu)) / 2;
    int y0 = 23;

    draw_text(p, x0, y0, scale, app->muted ? C_FAINT : C_TXT, buf);
    draw_text(p, x0 + wf + gap, y0 + 32, 1, C_CYAN, "MHz");

    const char *nm = fm_saved_name(app, app->freq);
    if (nm != NULL && *nm != '\0')
    {
        char fit[FM_NAME_LEN + 1];
        strncpy(fit, nm, FM_NAME_LEN);
        fit[FM_NAME_LEN] = '\0';
        while (text_w(fit, 1) > 280 && fit[0])
            fit[strlen(fit) - 1] = '\0';
        draw_text_center(p, 73, 1, C_AMBER, fit);
    }
    else
    {
        draw_text_center(p, 73, 1, C_FAINT, "MANUAL TUNE");
    }
}

static void draw_ruler(ui_panel_t *p, fm_app_t *app)
{
    const int x0 = 14, x1 = p->w - 14;
    const int y = 100;

    fill_rect(p, x0, y, x1 - x0, 4, C_PANEL2);

    for (int mhz = 88; mhz <= 108; mhz += 2)
    {
        int tx = x0 + (int)(((double)mhz - FM_BOTTOM) / (FM_TOP - FM_BOTTOM) * (x1 - x0));
        vline(p, tx, y - 3, 3, C_BORDER);
        vline(p, tx, y + 4, 2, C_BORDER);
    }

    for (int i = 0; i < app->count; i++)
    {
        double f = app->freq_list[i];
        if (f < FM_BOTTOM || f > FM_TOP) continue;
        int tx = x0 + (int)((f - FM_BOTTOM) / (FM_TOP - FM_BOTTOM) * (x1 - x0));
        fill_rect(p, tx - 1, y + 7, 3, 2, C_GREEN);
    }

    double t = (app->freq - FM_BOTTOM) / (FM_TOP - FM_BOTTOM);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    int mx = x0 + (int)(t * (x1 - x0));
    fill_rect(p, mx - 2, y - 7, 5, 10, C_CYAN);
    fill_rect(p, mx - 1, y - 9, 3, 2, C_CYAN);
}

static void draw_status_row(ui_panel_t *p, fm_app_t *app)
{
    int lev = app->radio.level;
    if (lev < 0) lev = 0;
    if (lev > 15) lev = 15;
    int pct = tea5767_signal_percent(&app->radio);
    uint16_t col = pct >= 60 ? C_GREEN : (pct >= 35 ? C_AMBER : C_RED);

    draw_text(p, 10, 112, 1, C_DIM, "SIG");

    const int sx = 42, sw = 8, sg = 2, sy = 113, sh = 11;
    for (int i = 0; i < 16; i++)
    {
        int x = sx + i * (sw + sg);
        fill_rect(p, x, sy, sw, sh, i < lev ? col : C_PANEL2);
    }

    char pb[8];
    snprintf(pb, sizeof(pb), "%d%%", pct);
    draw_text(p, sx + 16 * (sw + sg) + 2, 112, 1, col, pb);

    char ib[40];
    int idx = fm_find_nav(app, app->freq);
    if (app->count > 0 && idx >= 0)
        snprintf(ib, sizeof(ib), "%s %d/%d", app->mode == MODE_SCANNED ? "SCAN" : "SAVED", idx + 1, app->count);
    else
        snprintf(ib, sizeof(ib), "%s --/%d", app->mode == MODE_SCANNED ? "SCAN" : "SAVED", app->count);
    draw_text(p, p->w - 8 - text_w(ib, 1), 112, 1, C_DIM, ib);
}

static void draw_info_row(ui_panel_t *p, fm_app_t *app)
{
    char b[48];
    snprintf(b, sizeof(b), "IF %03d  LEV %02d/15", app->radio.if_counter, app->radio.level);
    draw_text(p, 10, 127, 1, C_DIM, b);

    const char *st = app->radio.stereo ? "STEREO" : "MONO";
    uint16_t sc = app->radio.stereo ? C_GREEN : C_DIM;
    draw_text(p, p->w - 10 - text_w(st, 1), 127, 1, sc, st);
}

static const char *const k_hints[] = {
    "/ , list   [ ] seek   . ; tune",
    "d save  x del  m mute  f mono",
    "0-9 direct tune   Enter retune",
    "s scan  c SAVED/SCANNED  o sound"
};
#define HINT_COUNT ((int)(sizeof(k_hints) / sizeof(k_hints[0])))

static void draw_footer(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 141, p->w, 1, C_BORDER);
    fill_rect(p, 0, 142, p->w, p->h - 142, C_PANEL);

    if (app->toast_on)
    {
        draw_text_center(p, 148, 1, C_AMBER, app->toast);
    }
    else
    {
        int page = (int)(fm_now_ms() / 4000.0) % HINT_COUNT;
        draw_text_center(p, 148, 1, C_DIM, k_hints[page]);
    }
}

/* ---- overlays --------------------------------------------------------- */

static void draw_entry_modal(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 0, p->w, p->h, C_BG);
    draw_header(p, app);

    const int x = 14, y = 28, w = p->w - 28, h = 96;
    fill_rect(p, x, y, w, h, C_PANEL);
    fill_rect(p, x, y, w, 1, C_CYAN);
    fill_rect(p, x, y + h - 1, w, 1, C_CYAN);

    draw_text_center(p, y + 6, 1, C_CYAN, "TUNE FREQUENCY");

    char s[12];
    snprintf(s, sizeof(s), "%s_", app->entry);
    draw_text_center(p, y + 34, 2, C_TXT, s);

    draw_text_center(p, y + h - 18, 1, C_DIM, "ENT ok  DEL back  ESC cancel");
}

static void draw_scan_overlay(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 0, p->w, p->h, C_BG);
    fill_rect(p, 0, 0, p->w, 20, C_PANEL);
    draw_text(p, 10, 2, 1, C_CYAN, "SCANNING 87.5-108 MHz");

    char b[24];
    snprintf(b, sizeof(b), "FOUND %d", app->scan_found);
    draw_text(p, p->w - 10 - text_w(b, 1), 2, 1, C_AMBER, b);

    char fb[12];
    snprintf(fb, sizeof(fb), "%.2f", app->freq);
    draw_text_center(p, 32, 2, C_TXT, fb);
    draw_text_center(p, 68, 1, C_CYAN, "MHz");

    const int bx = 20, by = 96, bw = p->w - 40, bh = 8;
    fill_rect(p, bx, by, bw, bh, C_PANEL2);
    int fw = (int)(bw * app->scan_progress);
    if (fw < 2) fw = 2;
    if (fw > bw) fw = bw;
    fill_rect(p, bx, by, fw, bh, C_CYAN);

    char pc[12];
    snprintf(pc, sizeof(pc), "%d%%", (int)(app->scan_progress * 100));
    draw_text_center(p, 112, 1, C_DIM, pc);

    draw_text_center(p, 146, 1, C_FAINT, "DEL : stop scanning");
}

static void draw_menu(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 0, p->w, p->h, C_BG);
    fill_rect(p, 0, 0, p->w, 20, C_PANEL);
    fill_rect(p, 0, 20, p->w, 1, C_BORDER);

    fill_rect(p, 5, 2, 34, 16, C_CYAN);
    draw_text(p, 9, 2, 1, C_BG, "SET");
    draw_text(p, 46, 2, 1, C_TXT, "SOUND & RECEPTION");

    static const int rows = FM_MENU_VISIBLE;
    int mtop = app->menu_sel < rows ? 0 : app->menu_sel - rows + 1;
    if (mtop > FM_MENU_ITEMS - rows) mtop = FM_MENU_ITEMS - rows;
    if (mtop < 0) mtop = 0;

    for (int i = 0; i < rows && mtop + i < FM_MENU_ITEMS; i++)
    {
        int idx = mtop + i;
        int y = 23 + i * 16;
        int sel = (idx == app->menu_sel);
        if (sel) fill_rect(p, 6, y - 1, p->w - 12, 16, C_PANEL2);
        draw_text(p, 10, y, 1, sel ? C_CYAN : C_FAINT, sel ? ">" : " ");
        char label[24], value[16];
        fm_menu_item(app, idx, label, sizeof(label), value, sizeof(value));
        draw_text(p, 24, y, 1, sel ? C_TXT : C_DIM, label);
        int vw = text_w(value, 1);
        draw_text(p, p->w - 12 - vw, y, 1, sel ? C_AMBER : C_DIM, value);
    }

    draw_text_center(p, 152, 1, C_FAINT, "UP/DN sel  L/R/ENT change  ESC back");
}

/* ---- frame ------------------------------------------------------------ */

void ui_draw(ui_panel_t *p, fm_app_t *app)
{
    if (app->scan_active)
    {
        draw_scan_overlay(p, app);
        present(p);
        return;
    }
    if (app->entering)
    {
        draw_entry_modal(p, app);
        present(p);
        return;
    }
    if (app->menu_on)
    {
        draw_menu(p, app);
        present(p);
        return;
    }

    fill_rect(p, 0, 0, p->w, p->h, C_BG);
    draw_header(p, app);
    draw_frequency(p, app);
    draw_ruler(p, app);
    draw_status_row(p, app);
    draw_info_row(p, app);
    draw_footer(p, app);
    present(p);
}

void ui_dump_ppm(ui_panel_t *p, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) return;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int y = 0; y < SCR_H; y++)
    {
        for (int x = 0; x < SCR_W; x++)
        {
            uint16_t c = p->back[(size_t)y * SCR_W + x];
            uint8_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            fputc((r << 3) | (r >> 2), f);
            fputc((g << 2) | (g >> 4), f);
            fputc((b << 3) | (b >> 2), f);
        }
    }
    fclose(f);
}
