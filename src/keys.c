/*
 * keys.c - evdev reader and key mapping for CardputerZero TCA8418.
 *
 * The kernel resolves the base / sym / fn layers itself, so events arrive
 * as final key codes.  The maps below mirror the m5stack keymap; a driver
 * that leaves the sym layer to userspace is handled by tracking code 389.
 */
#include "keys.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define ESC_LONG_MS 700

static const struct { unsigned short code; char ch; } s_alpha[] = {
    { KEY_Q, 'q' }, { KEY_W, 'w' }, { KEY_E, 'e' }, { KEY_R, 'r' },
    { KEY_T, 't' }, { KEY_Y, 'y' }, { KEY_U, 'u' }, { KEY_I, 'i' },
    { KEY_O, 'o' }, { KEY_P, 'p' },
    { KEY_A, 'a' }, { KEY_S, 's' }, { KEY_D, 'd' }, { KEY_F, 'f' },
    { KEY_G, 'g' }, { KEY_H, 'h' }, { KEY_J, 'j' }, { KEY_K, 'k' },
    { KEY_L, 'l' },
    { KEY_Z, 'z' }, { KEY_X, 'x' }, { KEY_C, 'c' }, { KEY_V, 'v' },
    { KEY_B, 'b' }, { KEY_N, 'n' }, { KEY_M, 'm' },
    { 0, 0 }
};

/* Sym-layer symbols the keymap emits directly as their own key codes. */
static const struct { unsigned short code; char ch; } s_sym_keys[] = {
    { 26, '!' }, { 27, '@' }, { 39, '#' }, { 40, '$' }, { 41, '%' },
    { 43, '^' }, { 51, '&' }, { 52, '*' }, { 53, '(' }, { 94, ')' },
    { 55, '~' }, { 69, '`' }, { 70, '_' }, { 71, '-' }, { 72, '+' },
    { 73, '=' }, { 74, '[' }, { 75, ']' }, { 76, '{' }, { 77, '}' },
    { 79, ';' }, { 80, ':' }, { 81, '\'' }, { 82, '"' }, { 83, '<' },
    { 85, '>' }, { 86, '\\' }, { 89, '|' }, { 90, ',' }, { 91, '.' },
    { 92, '/' }, { 93, '?' },
    { 0, 0 }
};

/* What a base key produces while SYM is held (userspace-layer fallback). */
static const struct { unsigned short code; char ch; } s_sym_of_base[] = {
    { KEY_1, '!' }, { KEY_2, '@' }, { KEY_3, '#' }, { KEY_4, '$' },
    { KEY_5, '%' }, { KEY_6, '^' }, { KEY_7, '&' }, { KEY_8, '*' },
    { KEY_9, '(' }, { KEY_0, ')' },
    { KEY_Q, '~' }, { KEY_W, '`' }, { KEY_E, '_' }, { KEY_R, '-' },
    { KEY_T, '+' }, { KEY_Y, '=' }, { KEY_U, '[' }, { KEY_I, ']' },
    { KEY_O, '{' }, { KEY_P, '}' },
    { KEY_A, ';' }, { KEY_S, ':' }, { KEY_D, '\'' }, { KEY_G, '"' },
    { KEY_H, '<' }, { KEY_J, '>' }, { KEY_K, '\\' }, { KEY_L, '|' },
    { KEY_V, ',' }, { KEY_B, '.' }, { KEY_N, '/' }, { KEY_M, '?' },
    { 0, 0 }
};

static int key_char_ascii(unsigned short code)
{
    for (int i = 0; s_alpha[i].code != 0; i++)
        if (s_alpha[i].code == code) return s_alpha[i].ch;
    if (code >= KEY_1 && code <= KEY_9) return '1' + (code - KEY_1);
    if (code == KEY_0) return '0';
    if (code == KEY_SPACE) return ' ';
    for (int i = 0; s_sym_keys[i].code != 0; i++)
        if (s_sym_keys[i].code == code) return s_sym_keys[i].ch;
    return -1;
}

static int key_char_sym(unsigned short code)
{
    for (int i = 0; s_sym_of_base[i].code != 0; i++)
        if (s_sym_of_base[i].code == code) return s_sym_of_base[i].ch;
    return -1;
}

static const char *find_keyboard(void)
{
    static const char *known[] = {
        "/dev/input/by-path/platform-3f804000.i2c-event",
        NULL
    };
    for (int i = 0; known[i] != NULL; i++)
        if (access(known[i], R_OK) == 0) return known[i];

    DIR *d = opendir("/dev/input");
    struct dirent *e;
    static char name[64];
    if (d == NULL) return NULL;
    while ((e = readdir(d)) != NULL)
    {
        if (strncmp(e->d_name, "event", 5) != 0) continue;
        snprintf(name, sizeof(name), "/dev/input/%.40s", e->d_name);
        closedir(d);
        return name;
    }
    closedir(d);
    return NULL;
}

int keys_open(fm_keys_t *k, const char *dev)
{
    memset(k, 0, sizeof(*k));
    k->fd = -1;
    const char *path = dev != NULL && *dev ? dev : find_keyboard();
    if (path == NULL) return -1;
    k->fd = open(path, O_RDONLY | O_NONBLOCK);
    return k->fd >= 0 ? 0 : -1;
}

void keys_close(fm_keys_t *k)
{
    if (k->fd >= 0) close(k->fd);
    k->fd = -1;
}

static void dispatch_press(fm_keys_t *k, fm_app_t *app, unsigned short code, int poll_only)
{
    if (poll_only)
    {
        if (code == KEY_DELETE) app->cancelled = 1;
        return;
    }

    if (app->menu_on)
    {
        switch (code)
        {
        case KEY_UP:    fm_menu_move(app, -1); return;
        case KEY_DOWN:  fm_menu_move(app, +1); return;
        case KEY_LEFT:  fm_menu_change(app, -1); return;
        case KEY_RIGHT: fm_menu_change(app, +1); return;
        case KEY_DELETE: fm_menu_close(app); return;
        default: break;
        }
    }
    else
    {
        switch (code)
        {
        case KEY_LEFT:  fm_next_prev(app, -1); return;
        case KEY_RIGHT: fm_next_prev(app, +1); return;
        case KEY_DOWN:  fm_seek(app, -1, NULL, NULL); return;
        case KEY_UP:    fm_seek(app, +1, NULL, NULL); return;
        case KEY_DELETE: app->cancelled = 1; return;
        default: break;
        }
    }

    int ch = key_char_ascii(code);
    if (ch < 0 && k->sym_host)
        ch = key_char_sym(code);
    if (ch < 0) return;

    if (k->shift_host && ch >= 'a' && ch <= 'z')
        ch = ch - 'a' + 'A';

    if (app->entering)
    {
        if (ch >= '0' && ch <= '9') fm_entry_append(app, (char)ch);
        else if (ch == '-' || ch == '.') fm_entry_append(app, '.');
        else if (ch == '`') fm_entry_cancel(app);
        return;
    }
    fm_handle_char(app, (char)ch);
}

static void dispatch_special(fm_keys_t *k, fm_app_t *app, unsigned short code, int down)
{
    if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT)
    {
        k->shift_host = down;
        return;
    }
    if (code == 389) { k->sym_host = down; return; }   /* SYM */
    if (code == 383) return;                            /* FN  */
    if (code == KEY_ENTER || code == KEY_SPACE)
    {
        if (down && app->menu_on)
        {
            fm_menu_change(app, +1);
        }
        else if (down && !app->entering)
        {
            if (app->toast_on) app->toast_on = 0;
            else fm_retune(app);
        }
        else if (down && app->entering)
        {
            fm_entry_confirm(app);
        }
        return;
    }
    if (code == KEY_BACKSPACE)
    {
        if (down && app->entering) fm_entry_backspace(app);
        else if (down && app->menu_on) fm_menu_close(app);
        return;
    }
}

void keys_poll(fm_keys_t *k, fm_app_t *app, int poll_only)
{
    if (k->fd < 0) return;

    struct input_event ev[16];
    ssize_t n;
    while ((n = read(k->fd, ev, sizeof(ev))) > 0)
    {
        int count = (int)(n / sizeof(ev[0]));
        for (int i = 0; i < count; i++)
        {
            if (ev[i].type != EV_KEY) continue;
            unsigned short code = ev[i].code;
            int value = ev[i].value;   /* 0 up, 1 down, 2 repeat */

            if (code == KEY_ESC)
            {
                if (value == 1)
                {
                    k->esc_down = 1;
                    k->esc_time = fm_now_ms();
                }
                else if (value == 0 && k->esc_down)
                {
                    k->esc_down = 0;
                    if (fm_now_ms() - k->esc_time >= ESC_LONG_MS)
                        k->exit_requested = 1;
                    else if (app->entering)
                        fm_entry_cancel(app);
                    else if (app->menu_on)
                        fm_menu_close(app);
                }
                continue;
            }

            if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT ||
                code == 389 || code == 383 ||
                code == KEY_ENTER || code == KEY_SPACE || code == KEY_BACKSPACE)
            {
                dispatch_special(k, app, code, value != 0);
                continue;
            }

            if (value == 1)
                dispatch_press(k, app, code, poll_only);
        }
    }
}
