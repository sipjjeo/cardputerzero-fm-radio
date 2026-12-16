/*
 * ui.c - native framebuffer rendering for CardputerZero (320x170 RGB565).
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
#include <dirent.h>

/* ---- palette ---------------------------------------------------------- */

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

#define C_BG     rgb565(0x0A, 0x10, 0x1E)
#define C_PANEL  rgb565(0x13, 0x1C, 0x30)
#define C_PANEL2 rgb565(0x22, 0x30, 0x4E)
#define C_BORDER rgb565(0x2A, 0x3A, 0x5C)
#define C_TXT    rgb565(0xEE, 0xF3, 0xFA)
#define C_DIM    rgb565(0x8D, 0x9B, 0xB8)
#define C_FAINT  rgb565(0x5B, 0x6A, 0x88)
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
    p->mem_mode = 0;

    if (fbdev != NULL && strcmp(fbdev, "none") == 0)
    {
        p->mem_mode = 1;
        p->w = SCR_W; p->h = SCR_H; p->bpp = 16;
        p->stride = SCR_W * 2;
        p->len = p->stride * SCR_H;
        p->mem = malloc(p->len);
        if (p->mem == NULL) return -1;
        p->map = p->mem;
        return 0;
    }

    const char *dev = fbdev != NULL && *fbdev ? fbdev : find_fb();
    if (dev == NULL) return -1;

    p->fd = open(dev, O_RDWR);
    if (p->fd < 0) return -1;

    struct fb_var_screeninfo vi;
    struct fb_fix_screeninfo fi;
    if (ioctl(p->fd, FBIOGET_VSCREENINFO, &vi) < 0 ||
        ioctl(p->fd, FBIOGET_FSCREENINFO, &fi) < 0)
    {
        close(p->fd); p->fd = -1;
        return -1;
    }
    p->w = (int)vi.xres;
    p->h = (int)vi.yres;
    p->bpp = (int)vi.bits_per_pixel;
    p->stride = (int)fi.line_length;
    p->len = fi.smem_len;

    p->map = mmap(NULL, p->len, PROT_READ | PROT_WRITE, MAP_SHARED, p->fd, 0);
    if (p->map == MAP_FAILED)
    {
        close(p->fd); p->fd = -1;
        return -1;
    }
    return 0;
}

void ui_close(ui_panel_t *p)
{
    if (p->mem_mode && p->mem) free(p->mem);
    if (p->map && !p->mem_mode) munmap(p->map, p->len);
    if (p->fd >= 0) close(p->fd);
    p->map = NULL; p->mem = NULL; p->fd = -1;
}

/* ---- primitives ------------------------------------------------------- */

static void put_pixel(ui_panel_t *p, int x, int y, uint16_t c)
{
    if (x < 0 || y < 0 || x >= p->w || y >= p->h) return;
    if (p->bpp == 32)
    {
        uint32_t *px = (uint32_t *)p->map;
        uint8_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
        px[y * (p->stride / 4) + x] =
            ((uint32_t)(r << 3) << 16) | ((uint32_t)(g << 2) << 8) | (b << 3);
    }
    else
    {
        uint16_t *px = (uint16_t *)p->map;
        px[y * (p->stride / 2) + x] = c;
    }
}

static void fill_rect(ui_panel_t *p, int x, int y, int w, int h, uint16_t c)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            put_pixel(p, i, j, c);
}

static void vline(ui_panel_t *p, int x, int y, int h, uint16_t c)
{
    for (int j = y; j < y + h; j++) put_pixel(p, x, j, c);
}

static int glyph_w(void) { return 8; }

static void draw_glyph(ui_panel_t *p, char ch, int x, int y, int scale, uint16_t fg)
{
    if (ch < 0x20 || ch > 0x7E) ch = ' ';
    const unsigned char *g = fm_font8x16[ch - 0x20];
    for (int row = 0; row < 16; row++)
    {
        unsigned char bits = g[row];
        for (int col = 0; col < 8; col++)
        {
            if (bits & (0x80 >> col))
            {
                for (int sy = 0; sy < scale; sy++)
                    for (int sx = 0; sx < scale; sx++)
                        put_pixel(p, x + col * scale + sx, y + row * scale + sy, fg);
            }
        }
    }
}

static int text_w(const char *s, int scale)
{
    return (int)strlen(s) * glyph_w() * scale;
}

static void draw_text(ui_panel_t *p, int x, int y, int scale, uint16_t fg, const char *s)
{
    int cx = x;
    for (const char *q = s; *q; q++)
    {
        draw_glyph(p, *q, cx, y, scale, fg);
        cx += glyph_w() * scale;
    }
}

static void draw_text_center(ui_panel_t *p, int y, int scale, uint16_t fg, const char *s)
{
    draw_text(p, (p->w - text_w(s, scale)) / 2, y, scale, fg, s);
}

/* ---- pages ------------------------------------------------------------ */

static const char *k_hints[] = {
    "/ , list   [ ] seek   d save",
    "x delete   c mode   m mute",
    "s scan   f mono   . ; tune",
    "0-9 enter freq   Enter retune",
    "ESC short back   long exit"
};

static void draw_header(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 0, p->w, 21, C_PANEL);
    fill_rect(p, 0, 21, p->w, 1, C_BORDER);

    fill_rect(p, 6, 3, 26, 15, C_CYAN);
    draw_text(p, 10, 4, 1, C_BG, "FM");

    draw_text(p, 38, 4, 1, C_DIM, app->mode == MODE_SCANNED ? "SCANNED" : "SAVED");

    const char *chip;
    uint16_t col;
    if (app->muted)            { chip = "MUTE";  col = C_RED; }
    else if (app->forced_mono){ chip = "MONO";  col = C_AMBER; }
    else if (app->radio.stereo){ chip = "STEREO"; col = C_GREEN; }
    else                       { chip = "MONO";  col = C_SLATE; }

    int tw = text_w(chip, 1);
    int cw = tw + 10;
    int cx = p->w - 6 - cw;
    fill_rect(p, cx, 3, cw, 15, col);
    draw_text(p, cx + 5, 4, 1, C_BG, chip);
}

static void draw_frequency(ui_panel_t *p, fm_app_t *app)
{
    char buf[12];
    snprintf(buf, sizeof(buf), "%.2f", app->freq);

    int wf = text_w(buf, 2);
    int wu = text_w("MHz", 1);
    int gap = 6;
    int x0 = (p->w - (wf + gap + wu)) / 2;

    draw_text(p, x0, 28, 2, app->muted ? C_FAINT : C_TXT, buf);
    draw_text(p, x0 + wf + gap, 44, 1, C_CYAN, "MHz");

    const char *nm = fm_saved_name(app, app->freq);
    if (nm != NULL && *nm != '\0')
    {
        char fit[FM_NAME_LEN + 1];
        strncpy(fit, nm, FM_NAME_LEN); fit[FM_NAME_LEN] = '\0';
        while (text_w(fit, 1) > 260 && fit[0])
            fit[strlen(fit) - 1] = '\0';
        draw_text_center(p, 66, 1, C_AMBER, fit);
    }
    else
    {
        draw_text_center(p, 66, 1, C_FAINT, "UNSAVED");
    }
}

static void draw_ruler(ui_panel_t *p, fm_app_t *app)
{
    const int x0 = 16, x1 = p->w - 16, y = 92, h = 3;
    fill_rect(p, x0, y, x1 - x0, h, C_PANEL2);

    for (double f = 90.0; f < 108.0; f += 5.0)
    {
        int tx = x0 + (int)((f - FM_BOTTOM) / (FM_TOP - FM_BOTTOM) * (x1 - x0));
        vline(p, tx, y, h, C_BORDER);
    }
    double t = (app->freq - FM_BOTTOM) / (FM_TOP - FM_BOTTOM);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    int mx = x0 + (int)(t * (x1 - x0));
    fill_rect(p, mx - 2, y - 4, 4, h + 8, C_CYAN);
}

static void draw_status_row(ui_panel_t *p, fm_app_t *app)
{
    int pct = tea5767_signal_percent(&app->radio);
    uint16_t col = pct >= 60 ? C_GREEN : (pct >= 35 ? C_AMBER : C_RED);
    const int bx = 14, by = 104, bw = 64, bh = 6;
    fill_rect(p, bx, by, bw, bh, C_PANEL2);
    int fw = bw * pct / 100;
    if (fw < 4) fw = 4;
    if (fw > bw) fw = bw;
    fill_rect(p, bx, by, fw, bh, col);

    char pb[12];
    snprintf(pb, sizeof(pb), "SIG %d%%", pct);
    draw_text(p, bx + bw + 6, by - 1, 1, col, pb);

    char ib[24];
    int idx = fm_find_nav(app, app->freq);
    if (app->count > 0 && idx >= 0)
        snprintf(ib, sizeof(ib), "%d/%d", idx + 1, app->count);
    else
        snprintf(ib, sizeof(ib), "--/%d", app->count);
    draw_text(p, p->w - 14 - text_w(ib, 1), by - 1, 1, C_TXT, ib);
}

static void draw_footer(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 139, p->w, 1, C_BORDER);
    fill_rect(p, 0, 140, p->w, p->h - 140, C_PANEL);

    if (app->toast_on)
    {
        draw_text_center(p, 148, 1, C_AMBER, app->toast);
    }
    else
    {
        int page = (int)((fm_now_ms() / 3000.0)) % 5;
        draw_text_center(p, 148, 1, C_DIM, k_hints[page]);
    }
}

static void draw_entry_modal(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 0, p->w, p->h, C_BG);
    draw_header(p, app);

    const int x = 14, y = 26, w = p->w - 28, h = 88;
    fill_rect(p, x, y, w, h, C_PANEL);
    fill_rect(p, x, y, w, 1, C_CYAN);
    fill_rect(p, x, y + h - 1, w, 1, C_CYAN);

    draw_text_center(p, y + 6, 1, C_CYAN, "TUNE FREQUENCY");

    char s[10];
    snprintf(s, sizeof(s), "%s_", app->entry);
    draw_text_center(p, y + 34, 2, C_TXT, s);

    draw_text_center(p, y + h - 16, 1, C_DIM, "ENT ok  DEL back  ESC exit");
}

static void draw_scan_overlay(ui_panel_t *p, fm_app_t *app)
{
    fill_rect(p, 0, 0, p->w, p->h, C_BG);
    draw_text(p, 12, 8, 1, C_CYAN, "SCANNING");

    char b[24];
    snprintf(b, sizeof(b), "FOUND %d", app->scan_found);
    draw_text(p, p->w - 12 - text_w(b, 1), 8, 1, C_AMBER, b);

    char fb[12];
    snprintf(fb, sizeof(fb), "%.2f", app->freq);
    draw_text_center(p, 40, 2, C_TXT, fb);
    draw_text_center(p, 76, 1, C_CYAN, "MHz");

    const int bx = 16, by = 100, bw = p->w - 32, bh = 6;
    fill_rect(p, bx, by, bw, bh, C_PANEL2);
    int fw = (int)(bw * app->scan_progress);
    if (fw < 4) fw = 4;
    if (fw > bw) fw = bw;
    fill_rect(p, bx, by, fw, bh, C_CYAN);

    char pc[12];
    snprintf(pc, sizeof(pc), "%d%%", (int)(app->scan_progress * 100));
    draw_text_center(p, by + 14, 1, C_DIM, pc);

    draw_text_center(p, 146, 1, C_FAINT, "DEL : stop scanning");
}

void ui_draw(ui_panel_t *p, fm_app_t *app)
{
    if (app->scan_active)
    {
        draw_scan_overlay(p, app);
        return;
    }
    tea5767_update(&app->radio);

    fill_rect(p, 0, 0, p->w, p->h, C_BG);
    if (app->entering)
        draw_entry_modal(p, app);
    else
    {
        draw_header(p, app);
        draw_frequency(p, app);
        draw_ruler(p, app);
        draw_status_row(p, app);
        draw_footer(p, app);
    }
}

void ui_dump_ppm(ui_panel_t *p, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) return;
    fprintf(f, "P6\n%d %d\n255\n", p->w, p->h);
    for (int y = 0; y < p->h; y++)
    {
        for (int x = 0; x < p->w; x++)
        {
            uint16_t c;
            if (p->bpp == 32)
            {
                uint32_t v = ((uint32_t *)p->map)[y * (p->stride / 4) + x];
                uint8_t r = (v >> 16) & 0xFF, g = (v >> 8) & 0xFF, b = v & 0xFF;
                fputc(r, f); fputc(g, f); fputc(b, f);
                continue;
            }
            c = ((uint16_t *)p->map)[y * (p->stride / 2) + x];
            uint8_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            fputc((r << 3) | (r >> 2), f);
            fputc((g << 2) | (g >> 4), f);
            fputc((b << 3) | (b >> 2), f);
        }
    }
    fclose(f);
}
