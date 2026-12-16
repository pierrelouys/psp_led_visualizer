/*
 * gfx.h - minimal direct-VRAM drawing (480x272, 32-bit ABGR) and cached text rows.
 */
#ifndef GFX_H
#define GFX_H

#include <psptypes.h>

#define GFX_W      480
#define GFX_H      272
#define GFX_STRIDE 512
#define GFX_ROWS   34      /* text rows, 8 px each */

#define COL_BLACK  0xFF000000u
#define COL_WHITE  0xFFFFFFFFu
#define COL_GREY   0xFFA0A0A0u
#define COL_DARK   0xFF202020u

void gfx_init(void);
void gfx_fill(int x, int y, int w, int h, u32 color);

/* Print one 67-column text row; only touches the screen if it changed. */
void gfx_text(int row, u32 color, const char *s);

void gfx_vsync(void);

#endif /* GFX_H */