/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - everything drawn on the screen. */
#include "loader.h"
#include "os.h"
#include "util.h"

#define W 384
#define H 216
#define FONT_MINI 0       /* PrintMini, 18 rows */
#define FONT_MM   1       /* MMPrintRef, 16 rows */

static const char cant_read[] = "Can't read";

static u16 *vram(void)
{
    return GetVRAMAddress();
}

void fill(int x0, int y0, int x1, int y1, int c)
{
    u16 *v = vram();
    int x, y;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            v[y * W + x] = (u16)c;
}

static void pixel(int x, int y, int c)
{
    vram()[y * W + x] = (u16)c;
}

/* Filled rectangle with corners cut by tab[d], d = rows to the nearer edge. */
static void rfill(int x0, int y0, int x1, int y1, int c, const u8 *tab, int len)
{
    int y, d, in;
    for (y = y0; y <= y1; y++) {
        d = y - y0 < y1 - y ? y - y0 : y1 - y;
        in = d < len ? tab[d] : 0;
        fill(x0 + in, y, x1 - in, y, c);
    }
}

static void text_call(int font, int *x, int *y, const char *s, int fg, int measure)
{
    if (font == FONT_MM)
        MMPrintRef(x, y, s, 0x42, -1, 0, 0, fg, -1, 1, measure);
    else
        PrintMini(x, y, s, 0x42, -1, 0, 0, fg, -1, 1, measure);
}

static int text_width(int font, const char *s)
{
    int x = 0, y = 0;
    text_call(font, &x, &y, s, 0, 1);
    return x;
}

static void text(int font, int x, int y, const char *s, int fg)
{
    text_call(font, &x, &y, s, fg, 0);
}

void status_bar(const char *title)
{
    Bdisp_AllClr_VRAM();
    fill(0, 0, W - 1, 22, C_BLACK);
    text(FONT_MINI, (W - text_width(FONT_MINI, title)) / 2, 5, title, C_WHITE);
    BatteryIcon(UpdateBatteryState());
}

/* Name under a cell, shortened until it fits in 90 pixels. */
static void cell_name(int x, int y, const char *name)
{
    char buf[64];
    int n, w;

    buf[0] = 0;
    str_cat(buf, name, sizeof(buf));
    n = str_len(buf);
    w = text_width(FONT_MM, buf);
    while (w > 90 && n > 1) {
        buf[--n] = 0;
        w = text_width(FONT_MM, buf);
    }
    text(FONT_MM, x + (92 - w) / 2, y + 45, buf, C_BLACK);
}

static void draw_cell(int i, int x, int y, int sel)
{
    static const u8 box[] = { 3, 1, 1 };
    const struct addin *a = addins[i];
    u16 *v = vram();
    int r, c;

    if (a->err == 0) {
        const u8 *const *icon = a->icon + (sel ? 3 : 0);
        for (r = 0; r < 44; r++) {
            for (c = 0; c < 92; c++) {
                int off = r * 184 + c * 2;     /* icons cross 4 KiB blocks */
                const u8 *p = icon[off >> 12] + (off & 0xFFF);
                v[(y + r) * W + x + c] = (u16)(p[0] << 8 | p[1]);
            }
        }
        fill(x, y + 44, x + 91, y + 63, C_WHITE);
    } else {
        fill(x, y, x + 91, y + 63, C_WHITE);
        rfill(x + 6, y + 5, x + 85, y + 42, sel ? C_BLACK : C_GREY, box, 3);
        text(FONT_MM, x + (92 - text_width(FONT_MM, cant_read)) / 2, y + 16, cant_read,
             sel ? C_WHITE : C_BLACK);
    }
    cell_name(x, y, display_name(a));
}

static void centred(int y, const char *s)
{
    text(FONT_MINI, (W - text_width(FONT_MINI, s)) / 2, y, s, C_BLACK);
}

void draw_menu(int cursor, int scroll)
{
    char num[24];
    int i, rows;

    status_bar("Add-ins");
    if (addin_count == 0) {
        if (scan_rc) {
            centred(96, "Can't read the storage");
            num[0] = 0;
            str_cat(num, "Error ", sizeof(num));
            int_str(scan_rc, num + 6);
            centred(120, num);
        } else {
            centred(96, "No add-ins");
            centred(120, "Copy g3a files to the storage");
        }
        return;
    }
    for (i = scroll * 4; i < addin_count && i < (scroll + 3) * 4; i++)
        draw_cell(i, 92 * (i % 4), 24 + 64 * (i / 4 - scroll), i == cursor);
    rows = (addin_count + 3) / 4;
    if (rows > 3) {
        int h = 190 * 3 / rows, top = 24 + 190 * scroll / rows;
        fill(374, top, 377, top + h - 1, C_BLACK);
        pixel(374, top, C_WHITE);
        pixel(377, top, C_WHITE);
        pixel(374, top + h - 1, C_WHITE);
        pixel(377, top + h - 1, C_WHITE);
    }
}

static void draw_sign(void)
{
    static const u8 hw[19] = { 1, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 9, 8, 7 };
    static const u8 mark[19] = { 0, 0, 0, 0, 0, 1, 2, 2, 2, 2, 2, 1, 0, 1, 2, 1, 0, 0, 0 };
    const int cx = 50, y0 = 103;
    int r, w, m;

    for (r = 0; r < 19; r++) {
        w = hw[r];
        if (r == 0 || r == 18) {
            fill(cx - w, y0 + r, cx + w, y0 + r, C_BLACK);
            continue;
        }
        fill(cx - w, y0 + r, cx + w, y0 + r, C_RED);
        pixel(cx - w, y0 + r, C_BLACK);
        pixel(cx + w, y0 + r, C_BLACK);
        m = mark[r];
        if (m > 0)
            fill(cx - m + 1, y0 + r, cx + m - 1, y0 + r, C_WHITE);
    }
}

void draw_box(const char *l1, const char *l2, int sign)
{
    static const u8 shadow[] = { 6, 5, 4, 3, 2, 1 };
    static const u8 border[] = { 5, 4, 3, 2, 1, 1 };
    static const u8 inside[] = { 5, 3, 2, 1, 1 };
    u16 *v = vram();
    int x, y, tx = sign ? 72 : 44;

    for (y = 23; y < H; y++)
        for (x = y & 1; x < W; x += 2)
            v[y * W + x] = C_BLACK;
    rfill(28, 74, 357, 155, C_BLACK, shadow, sizeof(shadow));
    rfill(27, 72, 355, 153, C_BLACK, border, sizeof(border));
    rfill(29, 74, 353, 151, C_WHITE, inside, sizeof(inside));
    if (l2) {
        text(FONT_MINI, tx, 92, l1, C_BLACK);
        text(FONT_MINI, tx, 116, l2, C_BLACK);
    } else {
        text(FONT_MINI, tx, 104, l1, C_BLACK);
    }
    if (sign)
        draw_sign();
}

static int detail_row(int y, const char *label, const char *value)
{
    text(FONT_MM, 12, y, label, C_BLACK);
    text(FONT_MM, 84, y, value, C_BLACK);
    return y + 22;
}

void draw_details(const struct addin *a)
{
    char buf[48];
    int y = 34;

    status_bar(display_name(a));
    y = detail_row(y, "File", a->fname);
    int_str((int)((a->size + 512) / 1024), buf);
    str_cat(buf, " KB", sizeof(buf));
    y = detail_row(y, "Size", buf);
    if (a->err) {
        buf[0] = 0;
        str_cat(buf, "Can't read this file (error ", sizeof(buf));
        int_str(a->err, buf + str_len(buf));
        str_cat(buf, ")", sizeof(buf));
        text(FONT_MM, 12, y, buf, C_BLACK);
    } else {
        if (a->ver[0] && a->ver[0] != ' ')
            y = detail_row(y, "Version", a->ver);
        if (a->date[0] && a->date[0] != ' ')
            detail_row(y, "Date", a->date);
    }
    text(FONT_MM, 12, 192, "Casio Unlocked 1.0", C_DIM);
}
