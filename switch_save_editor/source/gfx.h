/*
 * gfx.h —— libnx framebuffer 绘制（零依赖，1280x720）
 *
 * 只用 libnx 自带的 Framebuffer，不引入 SDL。
 * 文字用 font_gen.h 里的 24x24 点阵（中文由 gen_font.py 从系统字体生成）。
 */
#ifndef DCP_GFX_H
#define DCP_GFX_H

#include <stdint.h>
#include <stdbool.h>

#define GFX_W 1280
#define GFX_H 720

/* 颜色：RGBA8888 */
#define COL_BG        0xFF1E1E1E
#define COL_PANEL     0xFF2B2B2B
#define COL_TEXT      0xFFE8E8E8
#define COL_DIM       0xFF9A9A9A
#define COL_ACCENT    0xFF4FC3F7
#define COL_SELECT    0xFF37474F
#define COL_OK        0xFF66BB6A
#define COL_WARN      0xFFFFA726
#define COL_ERR       0xFFEF5350

bool gfx_init(void);
void gfx_exit(void);

void gfx_begin(void);
void gfx_end(void);

void gfx_clear(uint32_t color);
void gfx_rect(int x, int y, int w, int h, uint32_t color);
void gfx_rect_outline(int x, int y, int w, int h, uint32_t color);

/* 在 (x,y) 画一行文字（左上角对齐），返回画完后的 x */
int gfx_text(int x, int y, const char *utf8, uint32_t color);
/* 同上，但超过 max_w 就截断并补「…」 */
void gfx_text_clip(int x, int y, const char *utf8, int max_w, uint32_t color);
int gfx_text_width(const char *utf8);

#endif /* DCP_GFX_H */
