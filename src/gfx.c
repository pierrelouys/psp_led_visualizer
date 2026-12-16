/*
 * gfx.c - minimal direct-VRAM drawing on top of the PSPSDK debug screen.
 */
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspge.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"

#define TEXT_COLS 67

static u32 *g_vram = NULL;
static char g_last[GFX_ROWS][TEXT_COLS + 4];
static u32  g_last_col[GFX_ROWS];

void gfx_init(void)
{
    /* Sets 480x272, 32-bit frame buffer at the start of VRAM (uncached). */
    pspDebugScreenInit();
    g_vram = (u32 *)(0x40000000u | (u32)sceGeEdramGetAddr());
    memset(g_last, 0, sizeof(g_last));
    memset(g_last_col, 0, sizeof(g_last_col));
}

void gfx_fill(int x, int y, int w, int h, u32 color)
{
    int xx, yy;

    if (g_vram == NULL)
        return;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > GFX_W)
        w = GFX_W - x;
    if (y + h > GFX_H)
        h = GFX_H - y;
    if (w <= 0 || h <= 0)
        return;

    for (yy = y; yy < y + h; yy++) {
        u32 *row = g_vram + yy * GFX_STRIDE;
        for (xx = x; xx < x + w; xx++)
            row[xx] = color;
    }
}

void gfx_text(int row, u32 color, const char *s)
{
    char line[TEXT_COLS + 4];

    if (row < 0 || row >= GFX_ROWS)
        return;

    snprintf(line, sizeof(line), "%-*.*s", TEXT_COLS, TEXT_COLS, s ? s : "");
    if (g_last_col[row] == color && strcmp(g_last[row], line) == 0)
        return;

    strcpy(g_last[row], line);
    g_last_col[row] = color;

    pspDebugScreenSetTextColor(color);
    pspDebugScreenSetXY(0, row);
    pspDebugScreenPuts(line);
}

void gfx_vsync(void)
{
    sceDisplayWaitVblankStart();
}
