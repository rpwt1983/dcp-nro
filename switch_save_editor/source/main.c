/*
 * main.c —— 龙之皇冠 Pro 存档修改器（Switch homebrew nro）
 *
 * 页面：文件浏览 → 角色列表 → 9 套行囊 → 装备列表 → 编辑
 * 按键：十字键/摇杆 移动  A 确认  B 返回  X 保存  L/R 翻页  + 退出
 *
 * 存档格式与 PC/安卓完全一致（SAVE0.DAT），解析见 dcp_save.c。
 */
#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>

#include "dcp_save.h"
#include "gfx.h"
#include "tables_gen.h"

/* ---------------------------------------------------------------- 配置 */

#define MAX_ENTRIES 256
#define EDIT_FIELDS 19          /* 0..7 基础字段 + 8..15 词条 + 16 应用 + 17 全最大 + 18 还原 */

typedef enum {
    PAGE_FILE = 0,
    PAGE_CHAR,
    PAGE_BAG,
    PAGE_EQUIP,
    PAGE_EDIT,
    PAGE_PICK_ITEM,
    PAGE_PICK_AFFIX,
} Page;

typedef struct {
    char name[256];
    bool is_dir;
} DirEntry;

/* ---------------------------------------------------------------- 全局状态 */

static DcpSave g_save;
static uint8_t *g_snapshot = NULL;
static char g_path[512] = "sdmc:/switch";
static bool g_dirty = false;
static char g_msg[256] = "";
static int g_msg_frames = 0;

static Page g_page = PAGE_FILE;

static DirEntry g_dir[MAX_ENTRIES];
static int g_dir_count = 0;
static int g_dir_sel = 0;

static int g_char_sel = 0;
static int g_bag_sel = 0;
static int g_equip_sel = 0;
static int g_edit_sel = 0;

static DcpItem g_cur;           /* 当前编辑的副本 */
static bool g_has_cur = false;

static int g_pick_sel = 0;
/* 选择页的显示顺序：元素是 DCP_AFFIX[] / DCP_EQUIP[] 的下标（按名称序） */
static int g_pick_view[1024];
static int g_pick_view_count = 0;
static char g_pick_filter[128] = "";

/* ---------------------------------------------------------------- 工具 */

static void set_msg(const char *s)
{
    snprintf(g_msg, sizeof(g_msg), "%s", s);
    g_msg_frames = 120;
}

static int char_list_count(void)
{
    return g_save.char_count;
}

static DcpChar *cur_char(void)
{
    if (g_char_sel < 0 || g_char_sel >= g_save.char_count) {
        return NULL;
    }
    return &g_save.chars[g_char_sel];
}

static DcpBlock *cur_block(void)
{
    DcpChar *c = cur_char();
    if (!c || c->block_count <= 0) {
        return NULL;
    }
    return &c->blocks[0];
}

/* 行囊里第 n 件装备对应的格号（跳过道具格） */
static int bag_nth_slot(const DcpBlock *b, int bag, int nth)
{
    int n = 0;
    for (int s = 0; s < DCP_BAG_SLOT_COUNT; s++) {
        if (!b->bag_used[bag][s]) {
            continue;
        }
        const DcpItem *it = &b->bags[bag][s];
        if (it->flags & 0xFFFF) {
            int iid = (int)(it->flags & 0xFFFF);
            if (iid < DCP_ITEM_ID_MIN || iid > DCP_ITEM_ID_MAX) {
                continue;
            }
            if (n == nth) {
                return s;
            }
            n++;
        }
    }
    return -1;
}

static const char *equip_name(int id)
{
    int lo = 0, hi = DCP_EQUIP_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (DCP_EQUIP[mid].id == id) {
            return DCP_EQUIP[mid].name;
        }
        if (DCP_EQUIP[mid].id < id) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return "?";
}

static const char *affix_name(int id)
{
    if (id == 0 || id == 0xFFFF) {
        return "（空）";
    }
    int lo = 0, hi = DCP_AFFIX_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (DCP_AFFIX[mid].id == id) {
            return DCP_AFFIX[mid].name;
        }
        if (DCP_AFFIX[mid].id < id) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return "（未知）";
}

static const char *class_name(int cls)
{
    return (cls >= 0 && cls < 6) ? DCP_CLASS_NAMES[cls] : "?";
}

/* ---------------------------------------------------------------- 文件 */

static int cmp_entry(const void *a, const void *b)
{
    const DirEntry *x = (const DirEntry *)a;
    const DirEntry *y = (const DirEntry *)b;
    if (x->is_dir != y->is_dir) {
        return x->is_dir ? -1 : 1;
    }
    return strcasecmp(x->name, y->name);
}

static void scan_dir(void)
{
    g_dir_count = 0;
    DIR *d = opendir(g_path);
    if (!d) {
        set_msg("无法打开目录");
        return;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL && g_dir_count < MAX_ENTRIES) {
        if (strcmp(e->d_name, ".") == 0) {
            continue;
        }
        char full[768];
        snprintf(full, sizeof(full), "%s/%s", g_path, e->d_name);
        struct stat st;
        bool is_dir = (stat(full, &st) == 0) && S_ISDIR(st.st_mode);
        if (!is_dir) {
            if (strcmp(e->d_name, "..") == 0) {
                continue;
            }
            size_t n = strlen(e->d_name);
            if (n < 4 || strcasecmp(e->d_name + n - 4, ".DAT") != 0) {
                continue;
            }
        }
        snprintf(g_dir[g_dir_count].name, sizeof(g_dir[g_dir_count].name), "%s", e->d_name);
        g_dir[g_dir_count].is_dir = is_dir;
        g_dir_count++;
    }
    closedir(d);
    if (g_dir_count > 0) {
        qsort(g_dir, (size_t)g_dir_count, sizeof(DirEntry), cmp_entry);
    }
    g_dir_sel = 0;
}

static bool load_save_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        set_msg("打不开文件");
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 64 * 1024 * 1024) {
        fclose(f);
        set_msg("文件大小异常");
        return false;
    }
    uint8_t *buf = malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        set_msg("内存不足");
        return false;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) {
        free(buf);
        set_msg("读取不完整");
        return false;
    }

    dcp_free(&g_save);
    if (!dcp_load(&g_save, buf, sz)) {
        free(buf);
        set_msg("不是有效的 SAVE0.DAT（缺少 DCSD）");
        return false;
    }
    free(buf);

    free(g_snapshot);
    g_snapshot = malloc((size_t)g_save.size);
    if (g_snapshot) {
        memcpy(g_snapshot, g_save.data, (size_t)g_save.size);
    }

    snprintf(g_path, sizeof(g_path), "%s", path);
    g_dirty = false;
    g_char_sel = 0;
    g_bag_sel = 0;
    g_equip_sel = 0;
    g_edit_sel = 0;
    g_has_cur = false;
    g_page = PAGE_CHAR;

    char m[256];
    snprintf(m, sizeof(m), "已载入 %d 个角色，CRC %s",
             g_save.char_count, dcp_verify_crc(&g_save) ? "正常" : "不匹配");
    set_msg(m);
    return true;
}

static void save_save_file(void)
{
    if (!g_save.data) {
        set_msg("没有已打开的存档");
        return;
    }
    dcp_fix_crc(&g_save);
    FILE *f = fopen(g_path, "wb");
    if (!f) {
        set_msg("写入失败（只读？）");
        return;
    }
    size_t wr = fwrite(g_save.data, 1, (size_t)g_save.size, f);
    fclose(f);
    if (wr != (size_t)g_save.size) {
        set_msg("写入不完整");
        return;
    }
    if (g_snapshot) {
        memcpy(g_snapshot, g_save.data, (size_t)g_save.size);
    }
    g_dirty = false;
    set_msg("已保存（CRC 已重算）");
}

/* ---------------------------------------------------------------- 编辑动作 */

static void open_edit(void)
{
    DcpBlock *b = cur_block();
    if (!b) {
        return;
    }
    int slot = bag_nth_slot(b, g_bag_sel, g_equip_sel);
    if (slot < 0) {
        return;
    }
    g_cur = b->bags[g_bag_sel][slot];
    g_has_cur = true;
    g_edit_sel = 0;
    g_page = PAGE_EDIT;
}

static void apply_edit(void)
{
    DcpChar *c = cur_char();
    if (!c || !g_has_cur) {
        return;
    }
    int n = dcp_write_item(&g_save, c, &g_cur);
    if (n > 0) {
        g_dirty = true;
    }
    char m[128];
    snprintf(m, sizeof(m), n > 0 ? "已应用到内存（%d 处副本）" : "内容没有变化", n);
    set_msg(m);
}

static void max_all_affixes(void)
{
    if (!g_has_cur) {
        return;
    }
    int n = 0;
    for (int i = 0; i < 8; i++) {
        int id = g_cur.slots[i].id;
        if (id == 0 || id == 0xFFFF) {
            continue;       /* 空槽跳过，不写 */
        }
        g_cur.slots[i].val = 200.0f;
        n++;
    }
    char m[128];
    if (n > 0) {
        snprintf(m, sizeof(m), "已把 %d 条非空词条设为 200，按 A 应用", n);
    } else {
        snprintf(m, sizeof(m), "当前没有非空词条");
    }
    set_msg(m);
}

static void revert_current(void)
{
    DcpChar *c = cur_char();
    if (!c || !g_has_cur || !g_snapshot) {
        set_msg("没有可用的原始快照");
        return;
    }
    int n = dcp_restore_item(&g_save, c, &g_cur, g_snapshot);
    /* 重新从内存读出这一件，刷新表单 */
    DcpBlock *b = cur_block();
    if (b) {
        int slot = bag_nth_slot(b, g_bag_sel, g_equip_sel);
        if (slot >= 0) {
            g_cur = b->bags[g_bag_sel][slot];
        }
    }
    g_dirty = (memcmp(g_save.data, g_snapshot, (size_t)g_save.size) != 0);
    char m[128];
    snprintf(m, sizeof(m), n > 0 ? "已还原本页（%d 处副本）" : "没有可还原的改动", n);
    set_msg(m);
}

/* ---------------------------------------------------------------- 绘制 */

static void draw_header(const char *title)
{
    gfx_rect(0, 0, GFX_W, 56, COL_PANEL);
    gfx_text(24, 16, title, COL_ACCENT);
    if (g_dirty) {
        gfx_text(GFX_W - 200, 16, "● 未保存", COL_WARN);
    }
}

static void draw_footer(const char *hint)
{
    gfx_rect(0, GFX_H - 48, GFX_W, 48, COL_PANEL);
    gfx_text(24, GFX_H - 38, hint, COL_DIM);
}

static void draw_message(void)
{
    if (g_msg_frames <= 0) {
        return;
    }
    gfx_rect(24, GFX_H - 104, GFX_W - 48, 44, COL_SELECT);
    gfx_text(40, GFX_H - 94, g_msg, COL_TEXT);
}

static void draw_file_page(void)
{
    draw_header("选择存档文件");
    char line[256];
    snprintf(line, sizeof(line), "目录：%s", g_path);
    gfx_text_clip(24, 70, line, GFX_W - 48, COL_DIM);

    int y = 100;
    int visible = 14;
    int start = g_dir_sel - visible / 2;
    if (start < 0) {
        start = 0;
    }
    if (start + visible > g_dir_count) {
        start = g_dir_count - visible;
    }
    if (start < 0) {
        start = 0;
    }
    for (int i = start; i < g_dir_count && i < start + visible; i++) {
        bool sel = (i == g_dir_sel);
        if (sel) {
            gfx_rect(16, y - 4, GFX_W - 32, 36, COL_SELECT);
        }
        snprintf(line, sizeof(line), "%s%s", g_dir[i].is_dir ? "[目录] " : "      ",
                 g_dir[i].name);
        gfx_text_clip(32, y, line, GFX_W - 96, sel ? COL_TEXT : COL_DIM);
        y += 36;
    }
    if (g_dir_count == 0) {
        gfx_text(32, y, "（空目录）", COL_DIM);
    }
    draw_footer("十字键 移动   A 进入/打开   B 上级目录   + 退出");
}

static void draw_char_page(void)
{
    int visible = 16;
    int pages = (g_save.char_count + visible - 1) / visible;
    if (pages < 1) {
        pages = 1;
    }
    int cur_page = g_char_sel / visible + 1;
    char title[128];
    snprintf(title, sizeof(title), "角色列表 %d个  第%d/%d页",
             g_save.char_count, cur_page, pages);
    draw_header(title);
    int y = 76;
    int start = g_char_sel - visible / 2;
    if (start < 0) {
        start = 0;
    }
    if (start + visible > g_save.char_count) {
        start = g_save.char_count - visible;
    }
    if (start < 0) {
        start = 0;
    }
    char line[256];
    for (int i = start; i < g_save.char_count && i < start + visible; i++) {
        DcpChar *c = &g_save.chars[i];
        bool sel = (i == g_char_sel);
        if (sel) {
            gfx_rect(16, y - 4, GFX_W - 32, 36, COL_SELECT);
        }
        int n = c->block_count > 0 ? dcp_bag_equip_count(&c->blocks[0], 0) : 0;
        snprintf(line, sizeof(line), "%s  %s Lv%d  · 行囊1 %d 件  · %s",
                 c->name, class_name(c->cls), c->level, n,
                 c->is_player ? "玩家" : "伙伴");
        gfx_text_clip(32, y, line, GFX_W - 96, sel ? COL_TEXT : COL_DIM);
        y += 36;
    }
    if (g_save.char_count == 0) {
        gfx_text(32, y, "（没有识别到角色）", COL_DIM);
    }
    draw_footer("十字键 移动   A 查看行囊   B 返回文件   X 保存   + 退出");
}

static void draw_bag_page(void)
{
    DcpChar *c = cur_char();
    if (!c) {
        return;
    }
    draw_header(c->name);
    int y = 76;
    char line[256];
    for (int bag = 0; bag < DCP_BAG_CONFIG_COUNT; bag++) {
        bool sel = (bag == g_bag_sel);
        if (sel) {
            gfx_rect(16, y - 4, GFX_W - 32, 36, COL_SELECT);
        }
        int n = c->block_count > 0 ? dcp_bag_equip_count(&c->blocks[0], bag) : 0;
        snprintf(line, sizeof(line), "行囊%d  · %d 件装备%s", bag + 1, n,
                 bag == 0 ? "  · 当前穿戴" : "");
        gfx_text(32, y, line, sel ? COL_TEXT : COL_DIM);
        y += 36;
    }
    draw_footer("十字键 移动   A 查看装备   B 返回角色   X 保存   + 退出");
}

static void draw_equip_page(void)
{
    DcpChar *c = cur_char();
    DcpBlock *b = cur_block();
    if (!c || !b) {
        return;
    }
    char title[128];
    snprintf(title, sizeof(title), "%s · 行囊%d", c->name, g_bag_sel + 1);
    draw_header(title);

    int count = dcp_bag_equip_count(b, g_bag_sel);
    int y = 76;
    char line[320];
    if (count == 0) {
        gfx_text(32, y, "这套行囊没有装备", COL_DIM);
    }
    int visible = 15;
    int start = g_equip_sel - visible / 2;
    if (start < 0) {
        start = 0;
    }
    if (start + visible > count) {
        start = count - visible;
    }
    if (start < 0) {
        start = 0;
    }
    for (int i = start; i < count && i < start + visible; i++) {
        int slot = bag_nth_slot(b, g_bag_sel, i);
        if (slot < 0) {
            continue;
        }
        DcpItem *it = &b->bags[g_bag_sel][slot];
        bool sel = (i == g_equip_sel);
        if (sel) {
            gfx_rect(16, y - 4, GFX_W - 32, 36, COL_SELECT);
        }
        int iid = (int)(it->flags & 0xFFFF);
        snprintf(line, sizeof(line), "格%-2d %-16s %s  攻 %d-%d  耐 %.0f/%.0f  %d 词条",
                 slot, equip_name(iid),
                 it->quality < 6 ? DCP_QUALITY_NAMES[it->quality] : "?",
                 it->atk_min, it->atk_max,
                 (double)((int)it->dur - 8) / 100.0,
                 (double)((int)it->maxdur - 8) / 100.0,
                 (int)((it->flags >> 25) & 0xF));
        gfx_text_clip(32, y, line, GFX_W - 96, sel ? COL_TEXT : COL_DIM);
        y += 36;
    }
    draw_footer("十字键 移动   A 编辑   B 返回行囊   X 保存   + 退出");
}

static const char *edit_label(int i)
{
    static const char *names[8] = {
        "物品", "品质", "攻击最小", "攻击最大",
        "耐久当前", "耐久最大", "装备条件", "元素",
    };
    if (i >= 0 && i < 8) {
        return names[i];
    }
    if (i >= 8 && i < 16) {
        return NULL;    /* 词条动态生成 */
    }
    static const char *acts[3] = {"应用修改", "词条全最大", "还原本页"};
    return acts[i - 16];
}

static void edit_value_text(int idx, char *out, size_t cap)
{
    switch (idx) {
    case 0:
        snprintf(out, cap, "%s", equip_name((int)(g_cur.flags & 0xFFFF)));
        break;
    case 1:
        snprintf(out, cap, "%s",
                 g_cur.quality < 6 ? DCP_QUALITY_NAMES[g_cur.quality] : "?");
        break;
    case 2:
        snprintf(out, cap, "%d", g_cur.atk_min);
        break;
    case 3:
        snprintf(out, cap, "%d", g_cur.atk_max);
        break;
    case 4:
        snprintf(out, cap, "%.2f", (double)((int)g_cur.dur - 8) / 100.0);
        break;
    case 5:
        snprintf(out, cap, "%.2f", (double)((int)g_cur.maxdur - 8) / 100.0);
        break;
    case 6:
        snprintf(out, cap, "%d（LV %d）", g_cur.cond, g_cur.cond + 1);
        break;
    case 7:
        snprintf(out, cap, "%s",
                 g_cur.elem < 4 ? DCP_ELEM_NAMES[g_cur.elem] : "?");
        break;
    default:
        if (idx >= 8 && idx < 16) {
            int k = idx - 8;
            snprintf(out, cap, "%s = %g", affix_name(g_cur.slots[k].id),
                     (double)g_cur.slots[k].val);
        } else {
            out[0] = 0;
        }
        break;
    }
}

static void draw_edit_page(void)
{
    char title[128];
    snprintf(title, sizeof(title), "编辑 · 行囊%d 格%d",
             g_bag_sel + 1, g_cur.slot);
    draw_header(title);

    int y = 64;
    int row_h = 30;
    char line[320];
    char val[128];
    for (int i = 0; i < EDIT_FIELDS; i++) {
        bool sel = (i == g_edit_sel);
        if (sel) {
            gfx_rect(16, y - 3, GFX_W - 32, row_h - 2, COL_SELECT);
        }
        const char *lbl = edit_label(i);
        if (i < 8) {
            edit_value_text(i, val, sizeof(val));
            snprintf(line, sizeof(line), "%-10s %s", lbl, val);
        } else if (i < 16) {
            edit_value_text(i, val, sizeof(val));
            snprintf(line, sizeof(line), "词条%d     %s", i - 7, val);
        } else {
            snprintf(line, sizeof(line), "【 %s 】", lbl);
        }
        uint32_t col = sel ? COL_TEXT : COL_DIM;
        if (i >= 16) {
            col = sel ? COL_ACCENT : COL_DIM;
        }
        gfx_text_clip(32, y, line, GFX_W - 96, col);
        y += row_h;
    }
    draw_footer("A 选择/执行   左右 调整数值   B 返回   ");
}

/* 调系统软键盘输入文本。applet 模式下可能不可用，失败时返回 false。 */
static bool input_text(char *out, size_t cap, const char *guide)
{
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) {
        set_msg("无法打开系统键盘");
        return false;
    }
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetGuideText(&kbd, guide);
    out[0] = 0;
    Result rc = swkbdShow(&kbd, out, cap);
    swkbdClose(&kbd);
    if (R_FAILED(rc) || out[0] == 0) {
        return false;
    }
    return true;
}

/* 按名称序（DCP_*_ORDER）构建当前可见列表，并按 g_pick_filter 过滤。 */
static void rebuild_pick_view(bool affix)
{
    int total = affix ? DCP_AFFIX_count : DCP_EQUIP_count;
    const unsigned short *order = affix ? DCP_AFFIX_ORDER : DCP_EQUIP_ORDER;
    int cap = (int)(sizeof(g_pick_view) / sizeof(g_pick_view[0]));
    g_pick_view_count = 0;
    for (int k = 0; k < total && g_pick_view_count < cap; k++) {
        int idx = order[k];
        const char *name = affix ? DCP_AFFIX[idx].name : DCP_EQUIP[idx].name;
        if (g_pick_filter[0] && strstr(name, g_pick_filter) == NULL) {
            continue;
        }
        g_pick_view[g_pick_view_count++] = idx;
    }
}

static void draw_pick_page(bool affix)
{
    int total = affix ? DCP_AFFIX_count : DCP_EQUIP_count;
    int n = g_pick_view_count;
    int visible = 16;
    int pages = (n + visible - 1) / visible;
    if (pages < 1) {
        pages = 1;
    }
    int cur_page = g_pick_sel / visible + 1;
    if (cur_page > pages) {
        cur_page = pages;
    }

    char title[192];
    if (g_pick_filter[0]) {
        snprintf(title, sizeof(title), "%s 筛「%s」%d项  第%d/%d页",
                 affix ? "选择词条" : "选择物品", g_pick_filter, n, cur_page, pages);
    } else {
        snprintf(title, sizeof(title), "%s %d项(按名)  第%d/%d页",
                 affix ? "选择词条" : "选择物品", total, cur_page, pages);
    }
    draw_header(title);

    int y = 68;
    int start = g_pick_sel - visible / 2;
    if (start < 0) {
        start = 0;
    }
    if (start + visible > n) {
        start = n - visible;
    }
    if (start < 0) {
        start = 0;
    }
    char line[320];
    for (int i = start; i < n && i < start + visible; i++) {
        int idx = g_pick_view[i];
        bool sel = (i == g_pick_sel);
        if (sel) {
            gfx_rect(16, y - 4, GFX_W - 32, 36, COL_SELECT);
        }
        if (affix) {
            snprintf(line, sizeof(line), "0x%03X  %s", DCP_AFFIX[idx].id, DCP_AFFIX[idx].name);
        } else {
            snprintf(line, sizeof(line), "0x%03X  %s", DCP_EQUIP[idx].id, DCP_EQUIP[idx].name);
        }
        gfx_text_clip(32, y, line, GFX_W - 96, sel ? COL_TEXT : COL_DIM);
        y += 36;
    }
    if (n == 0) {
        gfx_text(32, y, "没有匹配项：按 X 清除筛选，或按 Y 重新搜索", COL_WARN);
    }
    draw_footer("十字键 移动   L/R 翻页   Y 搜索   X 清除   A 选定   B 取消");
}

static void draw_page(void)
{
    gfx_clear(COL_BG);
    switch (g_page) {
    case PAGE_FILE:
        draw_file_page();
        break;
    case PAGE_CHAR:
        draw_char_page();
        break;
    case PAGE_BAG:
        draw_bag_page();
        break;
    case PAGE_EQUIP:
        draw_equip_page();
        break;
    case PAGE_EDIT:
        draw_edit_page();
        break;
    case PAGE_PICK_ITEM:
        draw_pick_page(false);
        break;
    case PAGE_PICK_AFFIX:
        draw_pick_page(true);
        break;
    }
    draw_message();
}

/* ---------------------------------------------------------------- 输入 */

static int clamp(int v, int lo, int hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static void handle_file(u64 down)
{
    int page = 14;
    if (down & HidNpadButton_Up) {
        g_dir_sel = clamp(g_dir_sel - 1, 0, g_dir_count - 1);
    }
    if (down & HidNpadButton_Down) {
        g_dir_sel = clamp(g_dir_sel + 1, 0, g_dir_count - 1);
    }
    if (down & HidNpadButton_L) {
        g_dir_sel = clamp(g_dir_sel - page, 0, g_dir_count - 1);
    }
    if (down & HidNpadButton_R) {
        g_dir_sel = clamp(g_dir_sel + page, 0, g_dir_count - 1);
    }
    if (down & HidNpadButton_A) {
        if (g_dir_sel < 0 || g_dir_sel >= g_dir_count) {
            return;
        }
        char full[768];
        snprintf(full, sizeof(full), "%s/%s", g_path, g_dir[g_dir_sel].name);
        if (g_dir[g_dir_sel].is_dir) {
            snprintf(g_path, sizeof(g_path), "%s", full);
            scan_dir();
        } else {
            load_save_file(full);
        }
    }
    if (down & HidNpadButton_B) {
        if (strcmp(g_path, "sdmc:/") == 0 || strcmp(g_path, "sdmc:") == 0) {
            return;
        }
        char *slash = strrchr(g_path, '/');
        if (slash && slash != g_path) {
            *slash = 0;
            scan_dir();
        }
    }
}

static void handle_char(u64 down)
{
    if (down & HidNpadButton_Up) {
        g_char_sel = clamp(g_char_sel - 1, 0, char_list_count() - 1);
    }
    if (down & HidNpadButton_Down) {
        g_char_sel = clamp(g_char_sel + 1, 0, char_list_count() - 1);
    }
    if (down & HidNpadButton_A) {
        g_bag_sel = 0;
        g_equip_sel = 0;
        g_page = PAGE_BAG;
    }
    if (down & HidNpadButton_B) {
        g_page = PAGE_FILE;
        scan_dir();
    }
}

static void handle_bag(u64 down)
{
    if (down & HidNpadButton_Up) {
        g_bag_sel = clamp(g_bag_sel - 1, 0, DCP_BAG_CONFIG_COUNT - 1);
    }
    if (down & HidNpadButton_Down) {
        g_bag_sel = clamp(g_bag_sel + 1, 0, DCP_BAG_CONFIG_COUNT - 1);
    }
    if (down & HidNpadButton_A) {
        g_equip_sel = 0;
        g_page = PAGE_EQUIP;
    }
    if (down & HidNpadButton_B) {
        g_page = PAGE_CHAR;
    }
}

static void handle_equip(u64 down)
{
    DcpBlock *b = cur_block();
    int count = b ? dcp_bag_equip_count(b, g_bag_sel) : 0;
    if (down & HidNpadButton_Up) {
        g_equip_sel = clamp(g_equip_sel - 1, 0, count - 1);
    }
    if (down & HidNpadButton_Down) {
        g_equip_sel = clamp(g_equip_sel + 1, 0, count - 1);
    }
    if (down & HidNpadButton_A) {
        open_edit();
    }
    if (down & HidNpadButton_B) {
        g_page = PAGE_BAG;
    }
}

static void handle_edit(u64 down)
{
    if (down & HidNpadButton_Up) {
        g_edit_sel = clamp(g_edit_sel - 1, 0, EDIT_FIELDS - 1);
    }
    if (down & HidNpadButton_Down) {
        g_edit_sel = clamp(g_edit_sel + 1, 0, EDIT_FIELDS - 1);
    }

    bool left = (down & HidNpadButton_Left) != 0;
    bool right = (down & HidNpadButton_Right) != 0;

    if (g_edit_sel == 0 && (down & HidNpadButton_A)) {
        g_pick_sel = 0;
        g_pick_filter[0] = 0;
        rebuild_pick_view(false);
        g_page = PAGE_PICK_ITEM;
        return;
    }
    if (g_edit_sel >= 8 && g_edit_sel < 16 && (down & HidNpadButton_A)) {
        g_pick_sel = 0;
        g_pick_filter[0] = 0;
        rebuild_pick_view(true);

        /* 定位到当前词条，避免每次都从头翻 */
        int cur_id = g_cur.slots[g_edit_sel - 8].id;
        if (cur_id != 0 && cur_id != 0xFFFF) {
            for (int i = 0; i < g_pick_view_count; i++) {
                if (DCP_AFFIX[g_pick_view[i]].id == cur_id) {
                    g_pick_sel = i;
                    break;
                }
            }
        }
        g_page = PAGE_PICK_AFFIX;
        return;
    }
    if (g_edit_sel == 16 && (down & HidNpadButton_A)) {
        apply_edit();
        return;
    }
    if (g_edit_sel == 17 && (down & HidNpadButton_A)) {
        max_all_affixes();
        return;
    }
    if (g_edit_sel == 18 && (down & HidNpadButton_A)) {
        revert_current();
        return;
    }

    if (left || right) {
        int d = right ? 1 : -1;
        switch (g_edit_sel) {
        case 1:
            g_cur.quality = (uint8_t)clamp((int)g_cur.quality + d, 0, 5);
            break;
        case 2:
            g_cur.atk_min = (uint8_t)clamp((int)g_cur.atk_min + d, 0, 255);
            break;
        case 3:
            g_cur.atk_max = (uint8_t)clamp((int)g_cur.atk_max + d, 0, 255);
            break;
        case 4: {
            int v = (int)g_cur.dur + d * 100;
            g_cur.dur = (uint32_t)clamp(v, 0, 0x7FFFFF);
            break;
        }
        case 5: {
            int v = (int)g_cur.maxdur + d * 100;
            g_cur.maxdur = (uint32_t)clamp(v, 0, 0x7FFFFF);
            break;
        }
        case 6:
            g_cur.cond = (uint8_t)clamp((int)g_cur.cond + d, 0, 255);
            break;
        case 7:
            g_cur.elem = (uint8_t)clamp((int)g_cur.elem + d, 0, 3);
            break;
        default:
            if (g_edit_sel >= 8 && g_edit_sel < 16) {
                int k = g_edit_sel - 8;
                if (g_cur.slots[k].id == 0 || g_cur.slots[k].id == 0xFFFF) {
                    break;      /* 空槽不调数值 */
                }
                float v = g_cur.slots[k].val + (float)d;
                if (v < 0) {
                    v = 0;
                }
                if (v > 9999) {
                    v = 9999;
                }
                g_cur.slots[k].val = v;
            }
            break;
        }
        return;
    }

    if (down & HidNpadButton_B) {
        g_page = PAGE_EQUIP;
    }
}

static void handle_pick(bool affix, u64 down)
{
    int total = g_pick_view_count;
    int page = 16;

    if (down & HidNpadButton_Y) {
        char buf[128];
        if (input_text(buf, sizeof(buf), affix ? "搜索词条（可输入中文）" : "搜索物品")) {
            snprintf(g_pick_filter, sizeof(g_pick_filter), "%s", buf);
            rebuild_pick_view(affix);
            g_pick_sel = 0;
            char m[192];
            snprintf(m, sizeof(m), "筛选「%s」命中 %d 项", g_pick_filter, g_pick_view_count);
            set_msg(m);
        }
        return;
    }
    if (down & HidNpadButton_X) {
        if (g_pick_filter[0]) {
            g_pick_filter[0] = 0;
            rebuild_pick_view(affix);
            g_pick_sel = 0;
            set_msg("已清除筛选");
        }
        return;
    }

    if (down & HidNpadButton_Up) {
        g_pick_sel = clamp(g_pick_sel - 1, 0, total - 1);
    }
    if (down & HidNpadButton_Down) {
        g_pick_sel = clamp(g_pick_sel + 1, 0, total - 1);
    }
    if (down & HidNpadButton_L) {
        g_pick_sel = clamp(g_pick_sel - page, 0, total - 1);
    }
    if (down & HidNpadButton_R) {
        g_pick_sel = clamp(g_pick_sel + page, 0, total - 1);
    }
    if (down & HidNpadButton_A) {
        if (total <= 0) {
            return;
        }
        int idx = g_pick_view[g_pick_sel];
        if (affix) {
            int k = g_edit_sel - 8;
            if (k >= 0 && k < 8) {
                int new_id = DCP_AFFIX[idx].id;
                bool was_empty = (g_cur.slots[k].id == 0 || g_cur.slots[k].id == 0xFFFF);
                bool now_empty = (new_id == 0 || new_id == 0xFFFF);
                g_cur.slots[k].id = (uint16_t)new_id;
                if (now_empty) {
                    g_cur.slots[k].pad = 0;
                    g_cur.slots[k].val = 0.0f;
                } else if (was_empty) {
                    g_cur.slots[k].pad = 0xFFFF;
                }
            }
        } else {
            int new_id = DCP_EQUIP[idx].id;
            g_cur.flags = (g_cur.flags & ~0xFFFFu) | (uint32_t)new_id;
        }
        g_page = PAGE_EDIT;
    }
    if (down & HidNpadButton_B) {
        g_page = PAGE_EDIT;
    }
}

/* ---------------------------------------------------------------- main */

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    /* libnx 需要显式挂载 SD 卡，否则 fopen("sdmc:/...") 会失败 */
    fsdevMountSdmc();

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    if (!gfx_init()) {
        return 1;
    }

    /* SD 卡根目录 */
    snprintf(g_path, sizeof(g_path), "sdmc:/switch");
    struct stat st;
    if (stat(g_path, &st) != 0) {
        snprintf(g_path, sizeof(g_path), "sdmc:/");
    }
    scan_dir();

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);

        if (down & HidNpadButton_Plus) {
            break;
        }
        if ((down & HidNpadButton_X) && g_save.data) {
            save_save_file();
        }

        switch (g_page) {
        case PAGE_FILE:
            handle_file(down);
            break;
        case PAGE_CHAR:
            handle_char(down);
            break;
        case PAGE_BAG:
            handle_bag(down);
            break;
        case PAGE_EQUIP:
            handle_equip(down);
            break;
        case PAGE_EDIT:
            handle_edit(down);
            break;
        case PAGE_PICK_ITEM:
            handle_pick(false, down);
            break;
        case PAGE_PICK_AFFIX:
            handle_pick(true, down);
            break;
        }

        gfx_begin();
        draw_page();
        gfx_end();

        if (g_msg_frames > 0) {
            g_msg_frames--;
        }
    }

    gfx_exit();
    dcp_free(&g_save);
    free(g_snapshot);
    return 0;
}
