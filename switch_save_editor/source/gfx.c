/*
 * gfx.c —— libnx framebuffer 绘制实现
 *
 * 屏幕 1280x720，每个像素 4 字节（RGBA8888）。双缓冲由 Framebuffer 管理。
 */
#include <switch.h>
#include <string.h>

#include "gfx.h"
#include "font_gen.h"

static Framebuffer g_fb;
static bool g_inited = false;
static uint32_t *g_buf = NULL;
static uint32_t g_stride_px = 0;

bool gfx_init(void)
{
    if (g_inited) {
        return true;
    }
    if (R_FAILED(framebufferCreate(&g_fb, nwindowGetDefault(),
                                   GFX_W, GFX_H, PIXEL_FORMAT_RGBA_8888, 2))) {
        return false;
    }
    framebufferMakeLinear(&g_fb);
    g_inited = true;
    return true;
}

void gfx_exit(void)
{
    if (g_inited) {
        framebufferClose(&g_fb);
        g_inited = false;
    }
}

void gfx_begin(void)
{
    u32 stride = 0;
    g_buf = framebufferBegin(&g_fb, &stride);
    g_stride_px = stride / sizeof(uint32_t);
}

void gfx_end(void)
{
    framebufferEnd(&g_fb);
    g_buf = NULL;
}

void gfx_clear(uint32_t color)
{
    if (!g_buf) {
        return;
    }
    for (int y = 0; y < GFX_H; y++) {
        uint32_t *row = g_buf + (size_t)y * g_stride_px;
        for (int x = 0; x < GFX_W; x++) {
            row[x] = color;
        }
    }
}

void gfx_rect(int x, int y, int w, int h, uint32_t color)
{
    if (!g_buf) {
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > GFX_W) {
        w = GFX_W - x;
    }
    if (y + h > GFX_H) {
        h = GFX_H - y;
    }
    for (int i = 0; i < h; i++) {
        uint32_t *row = g_buf + (size_t)(y + i) * g_stride_px + x;
        for (int k = 0; k < w; k++) {
            row[k] = color;
        }
    }
}

void gfx_rect_outline(int x, int y, int w, int h, uint32_t color)
{
    gfx_rect(x, y, w, 2, color);
    gfx_rect(x, y + h - 2, w, 2, color);
    gfx_rect(x, y, 2, h, color);
    gfx_rect(x + w - 2, y, 2, h, color);
}

/* ---------------------------------------------------------------- UTF-8 */

static int utf8_next(const char **s, uint32_t *cp)
{
    const unsigned char *p = (const unsigned char *)*s;
    if (*p == 0) {
        return 0;
    }
    if (p[0] < 0x80) {
        *cp = p[0];
        *s += 1;
        return 1;
    }
    int n = 0;
    if ((p[0] & 0xE0) == 0xC0) {
        *cp = p[0] & 0x1F;
        n = 1;
    } else if ((p[0] & 0xF0) == 0xE0) {
        *cp = p[0] & 0x0F;
        n = 2;
    } else if ((p[0] & 0xF8) == 0xF0) {
        *cp = p[0] & 0x07;
        n = 3;
    } else {
        *cp = '?';
        *s += 1;
        return 1;
    }
    for (int i = 1; i <= n; i++) {
        if (p[i] == 0) {
            *s += i;
            return 1;
        }
        *cp = (*cp << 6) | (p[i] & 0x3F);
    }
    *s += n + 1;
    return 1;
}

/* 二分查找字形索引 */
static int glyph_index(uint32_t cp)
{
    int lo = 0;
    int hi = DCP_GLYPH_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t v = DCP_GLYPHS[mid].cp;
        if (v == cp) {
            return (int)DCP_GLYPHS[mid].index;
        }
        if (v < cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return -1;
}

static void draw_glyph(int x, int y, uint32_t cp, uint32_t color)
{
    int idx = glyph_index(cp);
    if (idx < 0 || !g_buf) {
        return;
    }
    const unsigned char *bits = DCP_FONT_BITS + (size_t)idx * DCP_FONT_BYTES_PER_GLYPH;
    int row_bytes = DCP_FONT_W / 8;
    for (int gy = 0; gy < DCP_FONT_H; gy++) {
        int py = y + gy;
        if (py < 0 || py >= GFX_H) {
            continue;
        }
        const unsigned char *row = bits + gy * row_bytes;
        uint32_t *dst = g_buf + (size_t)py * g_stride_px;
        for (int gx = 0; gx < DCP_FONT_W; gx++) {
            if (!(row[gx / 8] & (0x80 >> (gx % 8)))) {
                continue;
            }
            int px = x + gx;
            if (px < 0 || px >= GFX_W) {
                continue;
            }
            dst[px] = color;
        }
    }
}

int gfx_text(int x, int y, const char *utf8, uint32_t color)
{
    const char *s = utf8;
    uint32_t cp;
    int cx = x;
    while (utf8_next(&s, &cp)) {
        draw_glyph(cx, y, cp, color);
        cx += DCP_FONT_W;
    }
    return cx;
}

int gfx_text_width(const char *utf8)
{
    const char *s = utf8;
    uint32_t cp;
    int n = 0;
    while (utf8_next(&s, &cp)) {
        n++;
    }
    return n * DCP_FONT_W;
}

void gfx_text_clip(int x, int y, const char *utf8, int max_w, uint32_t color)
{
    int fit = max_w / DCP_FONT_W;
    if (fit <= 0) {
        return;
    }
    /* 先数字符总数，放不下就在末尾留一格画省略号 */
    int total = gfx_text_width(utf8) / DCP_FONT_W;
    const char *s = utf8;
    uint32_t cp;
    int cx = x;
    int n = 0;
    int limit = (total > fit) ? fit - 1 : total;
    while (n < limit && utf8_next(&s, &cp)) {
        draw_glyph(cx, y, cp, color);
        cx += DCP_FONT_W;
        n++;
    }
    if (total > fit) {
        draw_glyph(cx, y, 0x2026, color);   /* … */
    }
}
