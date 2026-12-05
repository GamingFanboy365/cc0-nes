/*
 * Zerocart - the classic menu bar along the top of the desktop window
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * File / Emulation / Video / Sound / Input / Help, with dropdowns and
 * submenus, drawn by us with our own font so it looks and behaves the same
 * on every system. It works with the mouse and the keyboard: Alt or F10
 * opens it, Alt+letter opens one menu, arrows move, Enter chooses, Esc
 * closes. Settings that need more room open the menu screens in a dialog
 * window (menu.c). The emulation pauses while a menu is open.
 *
 * The item lists are rebuilt from the app's state whenever they are drawn or
 * clicked, so check marks and shortcut names are always current.
 */
#include "app.h"

#include <stdio.h>
#include <string.h>

/* Top-level menus, then submenus. */
enum {
    MENU_FILE, MENU_EMULATION, MENU_VIDEO, MENU_SOUND, MENU_INPUT, MENU_HELP,
    MENU_COUNT,
    SUB_RECENT = MENU_COUNT, SUB_SIZE, SUB_COLORS, SUB_VOLUME, SUB_PORT2
};

static const char *const titles[MENU_COUNT] = {
    "File", "Emulation", "Video", "Sound", "Input", "Help"
};

/* What an item does. The ranges at the end carry an index. */
enum {
    ACT_NONE,
    ACT_OPEN, ACT_RECENT_CLEAR, ACT_SCREENSHOT, ACT_QUIT,
    ACT_PAUSE, ACT_RESET, ACT_POWER, ACT_FULL_MENU,
    ACT_FULLSCREEN, ACT_PICTURE,
    ACT_MUTE, ACT_SOUND,
    ACT_KEYS, ACT_PAD, ACT_HOTKEYS, ACT_CONTROLS_DEFAULT,
    ACT_ABOUT,
    ACT_RECENT = 1000, ACT_SIZE = 2000, ACT_COLORS = 3000, ACT_VOLUME = 4000,
    ACT_PORT2 = 5000
};

#define IT_CHECK 1u    /* has an on/off state, shown with a tick */
#define IT_ON 2u
#define IT_RADIO 4u    /* one of a group, shown with a dot when on */
#define IT_DISABLED 8u
#define IT_SEPARATOR 16u
#define IT_SUBMENU 32u /* `action` is the submenu */

#define MAX_ITEMS 16

typedef struct item {
    char label[64];
    char shortcut[24];
    int action;
    unsigned flags;
} item;

typedef struct box {
    int x, y, w, h;
} box;

/* Geometry, in menu pixels. */
#define TITLE_PAD 6
#define ROW_H 11
#define SEPARATOR_H 5
#define CHECK_W 14
#define SHORTCUT_GAP 16
#define ARROW_W 10

/* Colours (0x00RRGGBB; main.c makes them opaque). */
#define COLOR_BAR 0x0E1424u
#define COLOR_BAR_LINE 0x2A3450u
#define COLOR_MENU UI_COLOR_WINDOW
#define COLOR_BORDER 0x3A4870u
#define COLOR_SHADOW 0x04060Cu
#define COLOR_DISABLED 0x5A6274u

/* ------------------------------------------------------------------------ */
/* Building the menus                                                        */
/* ------------------------------------------------------------------------ */

static item *add(item *items, int *n, const char *label, int action, unsigned flags)
{
    item *it = &items[*n];
    if (*n >= MAX_ITEMS)
        return &items[MAX_ITEMS - 1];
    snprintf(it->label, sizeof it->label, "%s", label);
    it->shortcut[0] = '\0';
    it->action = action;
    it->flags = flags;
    (*n)++;
    return it;
}

static void separator(item *items, int *n)
{
    add(items, n, "", ACT_NONE, IT_SEPARATOR);
}

static void hotkey_shortcut(const app *a, item *it, int hotkey)
{
    int sc = a->cfg.hotkey[hotkey];
    if (sc != SDL_SCANCODE_UNKNOWN)
        snprintf(it->shortcut, sizeof it->shortcut, "%s",
                 SDL_GetScancodeName((SDL_Scancode)sc));
}

static unsigned on_if(int cond)
{
    return cond ? IT_ON : 0u;
}

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *back = strrchr(path, '\\');
    if (back && (!slash || back > slash))
        slash = back;
    return slash ? slash + 1 : path;
}

static int build(const app *a, int menu, item *items)
{
    unsigned game = a->rom ? 0u : IT_DISABLED;
    char label[64];
    item *it;
    int n = 0, i;

    switch (menu) {
    case MENU_FILE:
        it = add(items, &n, "Open ROM...", ACT_OPEN, 0);
        snprintf(it->shortcut, sizeof it->shortcut, "Ctrl+O");
        add(items, &n, "Recent games", SUB_RECENT, IT_SUBMENU);
        separator(items, &n);
        it = add(items, &n, "Take screenshot", ACT_SCREENSHOT, game);
        hotkey_shortcut(a, it, HOTKEY_SCREENSHOT);
        separator(items, &n);
        it = add(items, &n, "Quit", ACT_QUIT, 0);
        snprintf(it->shortcut, sizeof it->shortcut, "Ctrl+Q");
        break;
    case MENU_EMULATION:
        it = add(items, &n, "Pause", ACT_PAUSE, game | IT_CHECK | on_if(a->paused));
        hotkey_shortcut(a, it, HOTKEY_PAUSE);
        it = add(items, &n, "Reset", ACT_RESET, game);
        hotkey_shortcut(a, it, HOTKEY_RESET);
        add(items, &n, "Power cycle", ACT_POWER, game);
        separator(items, &n);
        add(items, &n, "Full-screen menu", ACT_FULL_MENU, 0);
        break;
    case MENU_VIDEO:
        add(items, &n, "Window size", SUB_SIZE, IT_SUBMENU);
        it = add(items, &n, "Fullscreen", ACT_FULLSCREEN, IT_CHECK | on_if(a->cfg.fullscreen));
        hotkey_shortcut(a, it, HOTKEY_FULLSCREEN);
        separator(items, &n);
        add(items, &n, "Colors", SUB_COLORS, IT_SUBMENU);
        add(items, &n, "Picture settings...", ACT_PICTURE, 0);
        break;
    case MENU_SOUND:
        add(items, &n, "Mute", ACT_MUTE, IT_CHECK | on_if(a->cfg.mute));
        add(items, &n, "Volume", SUB_VOLUME, IT_SUBMENU);
        separator(items, &n);
        add(items, &n, "Sound settings...", ACT_SOUND, 0);
        break;
    case MENU_INPUT:
        add(items, &n, "Port 2", SUB_PORT2, IT_SUBMENU);
        separator(items, &n);
        add(items, &n, "Keyboard keys...", ACT_KEYS, 0);
        add(items, &n, "Gamepad buttons...", ACT_PAD, 0);
        add(items, &n, "Hotkeys...", ACT_HOTKEYS, 0);
        separator(items, &n);
        add(items, &n, "Restore default controls", ACT_CONTROLS_DEFAULT, 0);
        break;
    case MENU_HELP:
        add(items, &n, "About Zerocart...", ACT_ABOUT, 0);
        break;
    case SUB_RECENT:
        for (i = 0; i < a->cfg.recent_count && i < MAX_ITEMS - 2; i++)
            add(items, &n, base_name(a->cfg.recent[i]), ACT_RECENT + i, 0);
        if (!a->cfg.recent_count)
            add(items, &n, "(none yet)", ACT_NONE, IT_DISABLED);
        separator(items, &n);
        add(items, &n, "Clear this list", ACT_RECENT_CLEAR,
            a->cfg.recent_count ? 0u : IT_DISABLED);
        break;
    case SUB_SIZE:
        for (i = 1; i <= 8; i++) {
            snprintf(label, sizeof label, "%dx  (%dx%d)", i, PPU_WIDTH * i, PPU_HEIGHT * i);
            add(items, &n, label, ACT_SIZE + i, IT_RADIO | on_if(a->cfg.scale == i));
        }
        break;
    case SUB_COLORS:
        add(items, &n, "2C02G PPU (most consoles)", ACT_COLORS + PPU_2C02G,
            IT_RADIO | on_if(a->cfg.ppu_revision == PPU_2C02G));
        add(items, &n, "2C02E PPU (early consoles)", ACT_COLORS + PPU_2C02E,
            IT_RADIO | on_if(a->cfg.ppu_revision == PPU_2C02E));
        add(items, &n, "Ideal (no hue skew)", ACT_COLORS + PPU_IDEAL,
            IT_RADIO | on_if(a->cfg.ppu_revision == PPU_IDEAL));
        break;
    case SUB_VOLUME:
        for (i = 100; i >= 0; i -= 10) {
            snprintf(label, sizeof label, "%d%%", i);
            add(items, &n, label, ACT_VOLUME + i, IT_RADIO | on_if(a->cfg.volume == i));
        }
        break;
    case SUB_PORT2:
        add(items, &n, "Automatic (from the ROM)", ACT_PORT2 + PORT2_AUTO,
            IT_RADIO | on_if(a->cfg.port2 == PORT2_AUTO));
        add(items, &n, "Controller", ACT_PORT2 + PORT2_CONTROLLER,
            IT_RADIO | on_if(a->cfg.port2 == PORT2_CONTROLLER));
        add(items, &n, "Arkanoid paddle", ACT_PORT2 + PORT2_PADDLE,
            IT_RADIO | on_if(a->cfg.port2 == PORT2_PADDLE));
        break;
    default:
        break;
    }
    return n;
}

static int selectable(const item *it)
{
    return !(it->flags & (IT_SEPARATOR | IT_DISABLED));
}

/* ------------------------------------------------------------------------ */
/* Layout                                                                    */
/* ------------------------------------------------------------------------ */

static int title_width(int m)
{
    return font_width(titles[m]) + 2 * TITLE_PAD;
}

static int title_x(int m)
{
    int x = 2, i;
    for (i = 0; i < m; i++)
        x += title_width(i);
    return x;
}

static int title_at(int x, int y)
{
    int m;
    if (y < 0 || y >= MENUBAR_H)
        return -1;
    for (m = 0; m < MENU_COUNT; m++)
        if (x >= title_x(m) && x < title_x(m) + title_width(m))
            return m;
    return -1;
}

static int row_height(const item *it)
{
    return (it->flags & IT_SEPARATOR) ? SEPARATOR_H : ROW_H;
}

static int row_top(const item *items, int index, const box *b)
{
    int y = b->y + 2, i;
    for (i = 0; i < index; i++)
        y += row_height(&items[i]);
    return y;
}

static box list_box(const app *a, const item *items, int n, int x, int y)
{
    int label_w = 0, short_w = 0, i;
    box b;
    for (i = 0; i < n; i++) {
        int lw = font_width(items[i].label), sw = font_width(items[i].shortcut);
        if (lw > label_w) label_w = lw;
        if (sw > short_w) short_w = sw;
    }
    b.w = CHECK_W + label_w + (short_w ? SHORTCUT_GAP + short_w : 0) + ARROW_W;
    if (b.w < 80)
        b.w = 80;
    b.h = 4;
    for (i = 0; i < n; i++)
        b.h += row_height(&items[i]);
    /* Keep it inside the window. */
    if (x + b.w > a->lay.menu_w - 1)
        x = a->lay.menu_w - 1 - b.w;
    if (x < 0)
        x = 0;
    if (y + b.h > a->lay.menu_h - 1)
        y = a->lay.menu_h - 1 - b.h;
    if (y < MENUBAR_H)
        y = MENUBAR_H;
    b.x = x;
    b.y = y;
    return b;
}

static box menu_box(const app *a, const item *items, int n)
{
    return list_box(a, items, n, title_x(a->bar_menu), MENUBAR_H);
}

/* The submenu opens beside its row, on the left if there's no room. */
static box sub_box(const app *a, const box *parent, const item *parent_items,
                   int parent_n, const item *items, int n)
{
    int row = 0, i;
    box b;
    for (i = 0; i < parent_n; i++) {
        if ((parent_items[i].flags & IT_SUBMENU) && parent_items[i].action == a->bar_sub) {
            row = i;
            break;
        }
    }
    b = list_box(a, items, n, parent->x + parent->w - 2, row_top(parent_items, row, parent) - 2);
    if (parent->x + parent->w - 2 + b.w > a->lay.menu_w - 1)
        b.x = parent->x - b.w + 2 > 0 ? parent->x - b.w + 2 : 0;
    return b;
}

static int inside(const box *b, int x, int y)
{
    return x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h;
}

static int row_at(const item *items, int n, const box *b, int y)
{
    int i;
    for (i = 0; i < n; i++) {
        int top = row_top(items, i, b);
        if (y >= top && y < top + row_height(&items[i]))
            return items[i].flags & IT_SEPARATOR ? -1 : i;
    }
    return -1;
}

/* Everything that's open right now, built and laid out. */
typedef struct open_menus {
    item items[MAX_ITEMS];
    int n;
    box b;
    item sub_items[MAX_ITEMS];
    int sub_n;
    box sub_b;
} open_menus;

static void lay_out(const app *a, open_menus *m)
{
    m->n = build(a, a->bar_menu, m->items);
    m->b = menu_box(a, m->items, m->n);
    m->sub_n = 0;
    if (a->bar_sub >= 0) {
        m->sub_n = build(a, a->bar_sub, m->sub_items);
        m->sub_b = sub_box(a, &m->b, m->items, m->n, m->sub_items, m->sub_n);
    }
}

/* ------------------------------------------------------------------------ */
/* Opening, closing and choosing                                             */
/* ------------------------------------------------------------------------ */

int menubar_visible(const app *a)
{
    return a->lay.bar_h > 0;
}

int menubar_is_open(const app *a)
{
    return a->bar_menu >= 0;
}

void menubar_close(app *a)
{
    a->bar_menu = a->bar_sub = -1;
    a->bar_row = a->bar_sub_row = -1;
}

/* Opens a menu with nothing highlighted, as a click does. */
static void open_menu(app *a, int menu)
{
    a->bar_menu = menu;
    a->bar_row = -1;
    a->bar_sub = -1;
    a->bar_sub_row = -1;
}

static void settings_changed(app *a)
{
    a->cfg_dirty = 1;
    app_save_settings(a);
}

static void run(app *a, int action)
{
    menubar_close(a);
    if (action >= ACT_PORT2) {
        a->cfg.port2 = action - ACT_PORT2;
        app_apply_port2(a);
        settings_changed(a);
    } else if (action >= ACT_VOLUME) {
        a->cfg.volume = action - ACT_VOLUME;
        a->cfg.mute = 0;
        settings_changed(a);
    } else if (action >= ACT_COLORS) {
        a->cfg.ppu_revision = action - ACT_COLORS;
        app_apply_video(a);
        settings_changed(a);
    } else if (action >= ACT_SIZE) {
        a->cfg.scale = action - ACT_SIZE;
        if (a->cfg.fullscreen)
            a->cfg.fullscreen = 0; /* picking a window size means a window */
        app_apply_video(a);
        settings_changed(a);
    } else if (action >= ACT_RECENT) {
        char path[SETTINGS_PATH_MAX];
        snprintf(path, sizeof path, "%s", a->cfg.recent[action - ACT_RECENT]);
        app_load_rom(a, path);
    } else {
        switch (action) {
        case ACT_OPEN: menu_open_dialog(a, SCREEN_FILES); break;
        case ACT_RECENT_CLEAR:
            a->cfg.recent_count = 0;
            settings_changed(a);
            break;
        case ACT_SCREENSHOT: app_screenshot(a); break;
        case ACT_QUIT: a->running = 0; break;
        case ACT_PAUSE: app_toggle_pause(a); break;
        case ACT_RESET: app_reset(a); break;
        case ACT_POWER:
            app_power_cycle(a);
            app_toast(a, "Power cycled", NULL);
            break;
        case ACT_FULL_MENU: menu_show(a); break;
        case ACT_FULLSCREEN: app_toggle_fullscreen(a); break;
        case ACT_PICTURE: menu_open_dialog(a, SCREEN_VIDEO); break;
        case ACT_MUTE:
            a->cfg.mute = !a->cfg.mute;
            settings_changed(a);
            break;
        case ACT_SOUND: menu_open_dialog(a, SCREEN_SOUND); break;
        case ACT_KEYS: menu_open_dialog(a, SCREEN_KEYS); break;
        case ACT_PAD: menu_open_dialog(a, SCREEN_PAD); break;
        case ACT_HOTKEYS: menu_open_dialog(a, SCREEN_HOTKEYS); break;
        case ACT_CONTROLS_DEFAULT:
            settings_default_controls(&a->cfg);
            app_apply_port2(a);
            settings_changed(a);
            app_toast(a, "Default controls restored", NULL);
            break;
        case ACT_ABOUT: menu_open_dialog(a, SCREEN_ABOUT); break;
        default: break;
        }
    }
}

/* Opens a submenu row's submenu, or runs a normal row. */
static void choose(app *a, const item *it, int in_sub)
{
    if (!selectable(it))
        return;
    if (!in_sub && (it->flags & IT_SUBMENU)) {
        open_menus m;
        a->bar_sub = it->action;
        a->bar_sub_row = -1;
        lay_out(a, &m);
        for (a->bar_sub_row = 0; a->bar_sub_row < m.sub_n; a->bar_sub_row++)
            if (selectable(&m.sub_items[a->bar_sub_row]))
                break;
        if (a->bar_sub_row == m.sub_n)
            a->bar_sub_row = -1;
        return;
    }
    run(a, it->action);
}

/* The next selectable row from `row` in direction `dir`, wrapping. */
static int step(const item *items, int n, int row, int dir)
{
    int i;
    for (i = 0; i < n; i++) {
        row = row < 0 ? (dir > 0 ? 0 : n - 1) : (row + dir + n) % n;
        if (selectable(&items[row]))
            return row;
    }
    return -1;
}

/* Opens a menu with its first row highlighted, as the keyboard does. */
static void open_first_row(app *a, int menu)
{
    open_menus m;
    open_menu(a, menu);
    lay_out(a, &m);
    a->bar_row = step(m.items, m.n, -1, 1);
}

void menubar_open(app *a, int menu)
{
    open_first_row(a, menu);
}

/* ------------------------------------------------------------------------ */
/* Mouse                                                                     */
/* ------------------------------------------------------------------------ */

int menubar_mouse_move(app *a, int x, int y)
{
    open_menus m;
    int t, row;

    a->mouse_x = x;
    a->mouse_y = y;
    if (!menubar_visible(a) || !menubar_is_open(a))
        return 0;

    t = title_at(x, y);
    if (t >= 0) {
        if (t != a->bar_menu)
            open_menu(a, t);
        return 1;
    }
    lay_out(a, &m);
    if (m.sub_n && inside(&m.sub_b, x, y)) {
        row = row_at(m.sub_items, m.sub_n, &m.sub_b, y);
        a->bar_sub_row = row >= 0 && selectable(&m.sub_items[row]) ? row : -1;
        return 1;
    }
    if (inside(&m.b, x, y)) {
        row = row_at(m.items, m.n, &m.b, y);
        if (row >= 0 && !selectable(&m.items[row]))
            row = -1;
        a->bar_row = row;
        if (row >= 0 && (m.items[row].flags & IT_SUBMENU)) {
            if (a->bar_sub != m.items[row].action) {
                a->bar_sub = m.items[row].action;
                a->bar_sub_row = -1;
            }
        } else if (row >= 0) {
            a->bar_sub = -1;
            a->bar_sub_row = -1;
        }
    }
    return 1;
}

int menubar_mouse_down(app *a, int x, int y, int button)
{
    open_menus m;
    int t, row;

    if (!menubar_visible(a))
        return 0;
    t = title_at(x, y);
    if (y >= 0 && y < MENUBAR_H) {
        if (t >= 0 && t != a->bar_menu)
            open_menu(a, t);
        else
            menubar_close(a);
        return 1;
    }
    if (!menubar_is_open(a))
        return 0;
    (void)button;

    lay_out(a, &m);
    if (m.sub_n && inside(&m.sub_b, x, y)) {
        row = row_at(m.sub_items, m.sub_n, &m.sub_b, y);
        if (row >= 0)
            choose(a, &m.sub_items[row], 1);
        return 1;
    }
    if (inside(&m.b, x, y)) {
        row = row_at(m.items, m.n, &m.b, y);
        if (row >= 0)
            choose(a, &m.items[row], 0);
        return 1;
    }
    menubar_close(a); /* a click outside closes the menu and does nothing else */
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Keyboard                                                                  */
/* ------------------------------------------------------------------------ */

static int menu_for_letter(SDL_Keycode key)
{
    int m;
    for (m = 0; m < MENU_COUNT; m++)
        if (key == SDLK_a + (titles[m][0] - 'A'))
            return m;
    return -1;
}


int menubar_key(app *a, const SDL_KeyboardEvent *k)
{
    SDL_Scancode sc = k->keysym.scancode;
    int alt = (k->keysym.mod & KMOD_ALT) != 0;
    int ctrl = (k->keysym.mod & KMOD_CTRL) != 0;
    open_menus m;

    if (sc == SDL_SCANCODE_LALT || sc == SDL_SCANCODE_RALT) {
        a->bar_alt = !k->repeat;
        return menubar_is_open(a);
    }
    a->bar_alt = 0;
    if (!menubar_visible(a)) {
        if (menubar_is_open(a))
            menubar_close(a);
        return 0;
    }

    if (!menubar_is_open(a)) {
        if (sc == SDL_SCANCODE_F10 && !alt && !ctrl) {
            open_first_row(a, MENU_FILE);
            return 1;
        }
        if (alt && !ctrl && menu_for_letter(k->keysym.sym) >= 0) {
            open_first_row(a, menu_for_letter(k->keysym.sym));
            return 1;
        }
        return 0;
    }

    lay_out(a, &m);
    if (alt && menu_for_letter(k->keysym.sym) >= 0) {
        open_first_row(a, menu_for_letter(k->keysym.sym));
        return 1;
    }
    switch (sc) {
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_DOWN: {
        int dir = sc == SDL_SCANCODE_UP ? -1 : 1;
        if (a->bar_sub >= 0 && a->bar_sub_row >= 0)
            a->bar_sub_row = step(m.sub_items, m.sub_n, a->bar_sub_row, dir);
        else {
            a->bar_row = step(m.items, m.n, a->bar_row, dir);
            a->bar_sub = -1;
        }
        break;
    }
    case SDL_SCANCODE_RIGHT:
        if (a->bar_sub < 0 && a->bar_row >= 0 && (m.items[a->bar_row].flags & IT_SUBMENU))
            choose(a, &m.items[a->bar_row], 0);
        else
            open_first_row(a, (a->bar_menu + 1) % MENU_COUNT);
        break;
    case SDL_SCANCODE_LEFT:
        if (a->bar_sub >= 0 && a->bar_sub_row >= 0) {
            a->bar_sub = -1;
            a->bar_sub_row = -1;
        } else {
            open_first_row(a, (a->bar_menu + MENU_COUNT - 1) % MENU_COUNT);
        }
        break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE:
        if (a->bar_sub >= 0 && a->bar_sub_row >= 0)
            choose(a, &m.sub_items[a->bar_sub_row], 1);
        else if (a->bar_row >= 0)
            choose(a, &m.items[a->bar_row], 0);
        break;
    case SDL_SCANCODE_ESCAPE:
        if (a->bar_sub >= 0 && a->bar_sub_row >= 0) {
            a->bar_sub = -1;
            a->bar_sub_row = -1;
        } else {
            menubar_close(a);
        }
        break;
    case SDL_SCANCODE_F10:
        menubar_close(a);
        break;
    default:
        break; /* other keys do nothing while a menu is open */
    }
    return 1;
}

int menubar_key_up(app *a, const SDL_KeyboardEvent *k)
{
    SDL_Scancode sc = k->keysym.scancode;
    if ((sc == SDL_SCANCODE_LALT || sc == SDL_SCANCODE_RALT) && a->bar_alt) {
        /* Alt pressed and let go on its own: open or close the menu bar. */
        a->bar_alt = 0;
        if (!menubar_visible(a))
            return 0;
        if (menubar_is_open(a))
            menubar_close(a);
        else
            open_first_row(a, MENU_FILE);
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Drawing                                                                   */
/* ------------------------------------------------------------------------ */

static void draw_tick(const font_target *t, int x, int y, uint32_t color)
{
    static const signed char pts[7][2] = {
        { 0, 3 }, { 1, 4 }, { 2, 5 }, { 3, 4 }, { 4, 3 }, { 5, 2 }, { 6, 1 }
    };
    int i;
    for (i = 0; i < 7; i++)
        ui_fill_rect(t, x + pts[i][0], y + pts[i][1], 1, 2, color);
}

static void draw_dot(const font_target *t, int x, int y, uint32_t color)
{
    ui_fill_rect(t, x + 1, y + 2, 3, 5, color);
    ui_fill_rect(t, x, y + 3, 5, 3, color);
}

static void draw_list(const font_target *t, const item *items, int n, const box *b,
                      int highlighted)
{
    int i;
    ui_fill_rect(t, b->x + 2, b->y + 2, b->w, b->h, COLOR_SHADOW);
    ui_fill_rect(t, b->x, b->y, b->w, b->h, COLOR_BORDER);
    ui_fill_rect(t, b->x + 1, b->y + 1, b->w - 2, b->h - 2, COLOR_MENU);
    for (i = 0; i < n; i++) {
        const item *it = &items[i];
        int y = row_top(items, i, b);
        uint32_t color = (it->flags & IT_DISABLED) ? COLOR_DISABLED : UI_COLOR_TEXT;
        if (it->flags & IT_SEPARATOR) {
            ui_fill_rect(t, b->x + 4, y + 2, b->w - 8, 1, COLOR_BORDER);
            continue;
        }
        if (i == highlighted)
            ui_fill_rect(t, b->x + 1, y, b->w - 2, ROW_H, UI_COLOR_HIGHLIGHT);
        if ((it->flags & IT_CHECK) && (it->flags & IT_ON))
            draw_tick(t, b->x + 4, y + 1, color);
        if ((it->flags & IT_RADIO) && (it->flags & IT_ON))
            draw_dot(t, b->x + 5, y + 1, color);
        font_draw(t, b->x + CHECK_W, y + 2, it->label, -1, color);
        if (it->shortcut[0])
            font_draw(t, b->x + b->w - ARROW_W - font_width(it->shortcut), y + 2,
                      it->shortcut, -1, i == highlighted ? UI_COLOR_TEXT : UI_COLOR_DIM);
        if (it->flags & IT_SUBMENU)
            font_draw(t, b->x + b->w - 8, y + 2, ">", -1, color);
    }
}

void menubar_draw(app *a)
{
    font_target t;
    int m;

    if (!menubar_visible(a))
        return;
    t.pixels = a->overlay;
    t.width = a->lay.menu_w;
    t.height = a->lay.menu_h;

    ui_fill_rect(&t, 0, 0, t.width, MENUBAR_H - 1, COLOR_BAR);
    ui_fill_rect(&t, 0, MENUBAR_H - 1, t.width, 1, COLOR_BAR_LINE);
    for (m = 0; m < MENU_COUNT; m++) {
        int x = title_x(m);
        int hover = !menubar_is_open(a) && title_at(a->mouse_x, a->mouse_y) == m;
        if (m == a->bar_menu)
            ui_fill_rect(&t, x, 0, title_width(m), MENUBAR_H - 1, UI_COLOR_HIGHLIGHT);
        else if (hover)
            ui_fill_rect(&t, x, 0, title_width(m), MENUBAR_H - 1, COLOR_BAR_LINE);
        font_draw(&t, x + TITLE_PAD, 2, titles[m], -1, UI_COLOR_TEXT);
        if (a->bar_alt || (menubar_is_open(a) && a->bar_row >= 0))
            ui_fill_rect(&t, x + TITLE_PAD, 10, FONT_GLYPH_W, 1, UI_COLOR_TEXT);
    }
    if (a->paused && a->rom) {
        static const char text[] = "Paused";
        font_draw(&t, t.width - font_width(text) - 6, 2, text, -1, UI_COLOR_TITLE);
    }

    if (menubar_is_open(a)) {
        open_menus om;
        lay_out(a, &om);
        draw_list(&t, om.items, om.n, &om.b, a->bar_row);
        if (om.sub_n)
            draw_list(&t, om.sub_items, om.sub_n, &om.sub_b, a->bar_sub_row);
    }
}
