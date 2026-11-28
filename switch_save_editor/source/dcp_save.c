/*
 * dcp_save.c —— SAVE0.DAT 解析实现（Switch 版）
 *
 * 逻辑逐条对应 dc_save_editor.py / SaveData.java：
 * 角色扫描 → 装备记录解析 → 9 套行囊 → CRC32 校验/重算 → 写回/还原。
 */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "dcp_save.h"

const char *DCP_CLASS_NAMES[6] = {"战士", "亚马逊", "精灵", "矮人", "女巫", "巫师"};
const char *DCP_QUALITY_NAMES[6] = {"S", "A", "B", "C", "D", "E"};
const char *DCP_ELEM_NAMES[4] = {"火", "冰", "雷", "白光"};

/* ------------------------------------------------------------------ 基础读写 */

uint16_t dcp_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

uint32_t dcp_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

float dcp_f32(const uint8_t *p)
{
    uint32_t v = dcp_u32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

void dcp_put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

void dcp_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

void dcp_put_f32(uint8_t *p, float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    dcp_put_u32(p, v);
}

/* ------------------------------------------------------------------ CRC32 */

static uint32_t crc_table[256];
static bool crc_ready = false;

static void crc_init(void)
{
    if (crc_ready) {
        return;
    }
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) {
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        crc_table[i] = c;
    }
    crc_ready = true;
}

static uint32_t crc32_buf(const uint8_t *buf, long len)
{
    crc_init();
    uint32_t c = 0xFFFFFFFFu;
    for (long i = 0; i < len; i++) {
        c = crc_table[(c ^ buf[i]) & 0xFF] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

bool dcp_verify_crc(const DcpSave *sv)
{
    if (!sv || !sv->data || sv->size < 8) {
        return false;
    }
    return dcp_u32(sv->data) == crc32_buf(sv->data + 4, sv->size - 4);
}

void dcp_fix_crc(DcpSave *sv)
{
    if (!sv || !sv->data || sv->size < 8) {
        return;
    }
    dcp_put_u32(sv->data, crc32_buf(sv->data + 4, sv->size - 4));
}

/* ------------------------------------------------------------------ 名字 */

static void read_name(const uint8_t *d, long size, long off, char *out, int cap)
{
    int n = 0;
    long i = 0;
    while (i < 64 && off + i < size) {
        uint8_t c = d[off + i];
        if (c == 0) {
            break;
        }
        if (c >= 0x20 && c < 0x7F) {
            if (n + 1 < cap) {
                out[n++] = (char)c;
            }
            i += 1;
        } else if (c >= 0xC2) {
            int extra = (c >= 0xE0) ? 2 : 1;
            if (off + i + extra >= size) {
                break;
            }
            if (n + extra + 1 < cap) {
                out[n++] = (char)c;
                for (int k = 1; k <= extra; k++) {
                    out[n++] = (char)d[off + i + k];
                }
            }
            i += extra + 1;
        } else {
            break;
        }
    }
    out[n] = 0;
}

static bool valid_name(const char *s)
{
    size_t len = strlen(s);
    if (len < 2 || len > 24) {
        return false;
    }
    unsigned char head = (unsigned char)s[0];
    bool head_ok = (head >= 'A' && head <= 'Z')
                || (head >= 'a' && head <= 'z')
                || (head >= 0xE4 && head <= 0xE9);   /* UTF-8 中文首字节 */
    if (!head_ok) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)s[i];
        bool ok = (ch >= '0' && ch <= '9')
               || (ch >= 'A' && ch <= 'Z')
               || (ch >= 'a' && ch <= 'z')
               || ch >= 0x80
               || ch == ' ' || ch == '_' || ch == '.' || ch == '\'' || ch == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool looks_like_character(const uint8_t *d, long size, long off)
{
    if (off < 0 || off + 0x40 > size) {
        return false;
    }
    char a[DCP_NAME_MAX], b[DCP_NAME_MAX];
    read_name(d, size, off, a, sizeof(a));
    if (a[0] == 0) {
        return false;
    }
    read_name(d, size, off + 8, b, sizeof(b));
    if (strcmp(a, b) != 0) {
        return false;
    }
    for (long p = off + 0x10; p < off + 0x40; p++) {
        if (d[p] != 0x00 && d[p] != 0x0A) {
            return false;
        }
    }
    return true;
}

static bool is_player_offset(long off)
{
    long delta = off - DCP_PLAYER_BASE;
    if (delta < 0 || (delta % DCP_BLOCK) != 0) {
        return false;
    }
    return (delta / DCP_BLOCK) < DCP_PLAYER_SLOTS;
}

/* ------------------------------------------------------------------ 记录 */

static bool is_record(const uint8_t *d, long size, long off)
{
    if (off < 0 || off + DCP_REC > size) {
        return false;
    }
    if (d[off + 0x4C] != 0x00 || d[off + 0x4D] != 0x01) {
        return false;
    }
    if (d[off + 0x52] != 0xFF) {
        return false;
    }
    uint32_t flags = dcp_u32(d + off + 0x40);
    uint32_t hi = (flags >> 24) & 0xFF;
    if (!((hi >= 0x20 && hi <= 0x3F) || (hi >= 0x60 && hi <= 0x7F))) {
        return false;
    }
    uint32_t maxdur = dcp_u32(d + off + 0x48);
    if (!(maxdur > 1000 && maxdur < 1000000)) {
        return false;
    }
    if ((flags & 0xFFFF) >= 0x800) {
        return false;
    }
    if (d[off + 0x4E] > 0x40 || d[off + 0x4F] > 0x0A) {
        return false;
    }
    return true;
}

static void parse_record(const uint8_t *d, long off, DcpItem *it)
{
    memset(it, 0, sizeof(*it));
    it->offset = (int)off;
    for (int k = 0; k < 8; k++) {
        long o = off + k * 8;
        it->slots[k].id = dcp_u16(d + o);
        it->slots[k].pad = dcp_u16(d + o + 2);
        it->slots[k].val = dcp_f32(d + o + 4);
    }
    it->flags = dcp_u32(d + off + 0x40);
    it->dur = dcp_u32(d + off + 0x44);
    it->maxdur = dcp_u32(d + off + 0x48);
    it->cond = d[off + 0x4E];
    it->elem = d[off + 0x4F];
    it->atk_min = d[off + 0x50];
    it->atk_max = d[off + 0x51];
    it->quality = d[off + 0x53];
    it->bag = -1;
    it->slot = -1;
    it->used = true;
}

static long bag_record_offset(long rec_off, int bag, int slot)
{
    return rec_off + DCP_BAG_REC_BASE + (long)bag * DCP_BAG_CONFIG_STRIDE
         + (long)slot * DCP_REC;
}

static bool is_equip_id(int iid)
{
    return iid >= DCP_ITEM_ID_MIN && iid <= DCP_ITEM_ID_MAX;
}

static bool is_bag_item(int iid)
{
    if (iid == 0 || iid == 0xFFFF) {
        return false;
    }
    return is_equip_id(iid) || iid == DCP_CONSUMABLE_ID;
}

DcpItem *dcp_bag_item(DcpBlock *b, int bag, int slot)
{
    if (!b || bag < 0 || bag >= DCP_BAG_CONFIG_COUNT
        || slot < 0 || slot >= DCP_BAG_SLOT_COUNT) {
        return NULL;
    }
    return b->bag_used[bag][slot] ? &b->bags[bag][slot] : NULL;
}

int dcp_bag_equip_count(const DcpBlock *b, int bag)
{
    if (!b || bag < 0 || bag >= DCP_BAG_CONFIG_COUNT) {
        return 0;
    }
    int n = 0;
    for (int s = 0; s < DCP_BAG_SLOT_COUNT; s++) {
        if (!b->bag_used[bag][s]) {
            continue;
        }
        const DcpItem *it = &b->bags[bag][s];
        if (is_equip_id((int)(it->flags & 0xFFFF))) {
            n++;
        }
    }
    return n;
}

/* ------------------------------------------------------------------ 载入 */

static bool add_char(DcpSave *sv, DcpChar *c)
{
    if (sv->char_count >= sv->char_cap) {
        int cap = sv->char_cap ? sv->char_cap * 2 : 32;
        DcpChar *p = realloc(sv->chars, (size_t)cap * sizeof(DcpChar));
        if (!p) {
            return false;
        }
        sv->chars = p;
        sv->char_cap = cap;
    }
    sv->chars[sv->char_count++] = *c;
    return true;
}

static bool add_block(DcpChar *c, const DcpBlock *b)
{
    if (c->block_count >= c->block_cap) {
        int cap = c->block_cap ? c->block_cap * 2 : 2;
        DcpBlock *p = realloc(c->blocks, (size_t)cap * sizeof(DcpBlock));
        if (!p) {
            return false;
        }
        c->blocks = p;
        c->block_cap = cap;
    }
    c->blocks[c->block_count++] = *b;
    return true;
}

void dcp_free(DcpSave *sv)
{
    if (!sv) {
        return;
    }
    for (int i = 0; i < sv->char_count; i++) {
        free(sv->chars[i].blocks);
    }
    free(sv->chars);
    free(sv->data);
    memset(sv, 0, sizeof(*sv));
}

bool dcp_load(DcpSave *sv, const uint8_t *raw, long size)
{
    memset(sv, 0, sizeof(*sv));
    if (!raw || size < 0x54 || raw[4] != 'D' || raw[5] != 'C'
        || raw[6] != 'S' || raw[7] != 'D') {
        return false;
    }
    sv->data = malloc((size_t)size);
    if (!sv->data) {
        return false;
    }
    memcpy(sv->data, raw, (size_t)size);
    sv->size = size;

    /* 逐字节扫描角色块 */
    for (long off = 0; off + 0x50 < size; off++) {
        if (!looks_like_character(sv->data, size, off)) {
            continue;
        }
        char raw_name[DCP_NAME_MAX];
        read_name(sv->data, size, off, raw_name, sizeof(raw_name));
        if (!valid_name(raw_name)) {
            continue;
        }

        DcpBlock b;
        memset(&b, 0, sizeof(b));
        /* 名字可能连续写两遍，去重 */
        size_t rl = strlen(raw_name);
        if (rl % 2 == 0 && rl >= 4) {
            size_t h = rl / 2;
            if (memcmp(raw_name, raw_name + h, h) == 0) {
                raw_name[h] = 0;
            }
        }
        strncpy(b.name, raw_name, DCP_NAME_MAX - 1);
        b.name_offset = (int)off;
        b.rec_offset = (int)(off - DCP_REC_NAME_OFFSET);
        b.is_player = is_player_offset(off);

        int cls_off = b.rec_offset + DCP_F_CLASS;
        b.cls = (cls_off >= 0 && cls_off < size) ? sv->data[cls_off] : 0xFF;
        int lv_off = b.rec_offset + DCP_F_LEVEL;
        b.level = ((lv_off >= 0 && lv_off < size) ? sv->data[lv_off] : 0) + 1;

        /* 9 套行囊 × 10 格 */
        for (int bag = 0; bag < DCP_BAG_CONFIG_COUNT; bag++) {
            for (int slot = 0; slot < DCP_BAG_SLOT_COUNT; slot++) {
                long o = bag_record_offset(b.rec_offset, bag, slot);
                if (o < 0 || o + DCP_REC > size) {
                    continue;
                }
                int iid = dcp_u16(sv->data + o + 0x40);
                if (!is_bag_item(iid)) {
                    continue;
                }
                parse_record(sv->data, o, &b.bags[bag][slot]);
                b.bags[bag][slot].bag = bag;
                b.bags[bag][slot].slot = slot;
                b.bag_used[bag][slot] = true;
            }
        }

        /* 按 (名字, 行囊指纹) 去重合并副本 */
        bool merged = false;
        for (int i = 0; i < sv->char_count && !merged; i++) {
            DcpChar *c = &sv->chars[i];
            if (strcmp(c->name, b.name) != 0) {
                continue;
            }
            bool same = true;
            for (int bag = 0; bag < DCP_BAG_CONFIG_COUNT && same; bag++) {
                for (int slot = 0; slot < DCP_BAG_SLOT_COUNT && same; slot++) {
                    bool u1 = c->blocks[0].bag_used[bag][slot];
                    bool u2 = b.bag_used[bag][slot];
                    if (u1 != u2) {
                        same = false;
                    } else if (u1 && c->blocks[0].bags[bag][slot].flags
                                    != b.bags[bag][slot].flags) {
                        same = false;
                    }
                }
            }
            if (same) {
                add_block(c, &b);
                c->is_player = c->is_player || b.is_player;
                merged = true;
            }
        }
        if (!merged) {
            DcpChar c;
            memset(&c, 0, sizeof(c));
            strncpy(c.name, b.name, DCP_NAME_MAX - 1);
            c.is_player = b.is_player;
            c.cls = b.cls;
            c.level = b.level;
            add_block(&c, &b);
            if (!add_char(sv, &c)) {
                free(c.blocks);
                dcp_free(sv);
                return false;
            }
        }
    }
    return sv->char_count > 0;
}

/* ------------------------------------------------------------------ 写回 */

static void write_at(uint8_t *data, long off, const DcpItem *src)
{
    for (int k = 0; k < 8; k++) {
        const DcpAffix *a = &src->slots[k];
        bool empty = (a->id == 0 || a->id == 0xFFFF);
        dcp_put_u16(data + off + k * 8, a->id);
        dcp_put_u16(data + off + k * 8 + 2, empty ? 0 : a->pad);
        /* 空槽一律写 0：避免「空词条带 200」这类脏数据落盘 */
        dcp_put_f32(data + off + k * 8 + 4, empty ? 0.0f : a->val);
    }
    int cnt = 0;
    for (int k = 0; k < 8; k++) {
        if (src->slots[k].id != 0 && src->slots[k].id != 0xFFFF) {
            cnt++;
        }
    }
    uint32_t flags = (src->flags & ~0x1E000000u) | ((uint32_t)(cnt & 0xF) << 25);
    dcp_put_u32(data + off + 0x40, flags);
    dcp_put_u32(data + off + 0x44, src->dur);
    dcp_put_u32(data + off + 0x48, src->maxdur);
    data[off + 0x4E] = src->cond;
    data[off + 0x4F] = src->elem;
    data[off + 0x50] = src->atk_min;
    data[off + 0x51] = src->atk_max;
    data[off + 0x53] = src->quality;
}

int dcp_write_item(DcpSave *sv, DcpChar *ch, const DcpItem *edited)
{
    if (!sv || !ch || !edited) {
        return 0;
    }
    int n = 0;
    for (int i = 0; i < ch->block_count; i++) {
        DcpBlock *b = &ch->blocks[i];
        DcpItem *dst = dcp_bag_item(b, edited->bag, edited->slot);
        if (!dst) {
            continue;
        }
        write_at(sv->data, dst->offset, edited);
        DcpItem fresh;
        parse_record(sv->data, dst->offset, &fresh);
        fresh.bag = dst->bag;
        fresh.slot = dst->slot;
        *dst = fresh;
        n++;
    }
    return n;
}

int dcp_restore_item(DcpSave *sv, DcpChar *ch, const DcpItem *target,
                     const uint8_t *snapshot)
{
    if (!sv || !ch || !target || !snapshot) {
        return 0;
    }
    int n = 0;
    for (int i = 0; i < ch->block_count; i++) {
        DcpBlock *b = &ch->blocks[i];
        DcpItem *dst = dcp_bag_item(b, target->bag, target->slot);
        if (!dst) {
            continue;
        }
        long off = dst->offset;
        if (off < 0 || off + DCP_REC > sv->size) {
            continue;
        }
        memcpy(sv->data + off, snapshot + off, DCP_REC);
        DcpItem fresh;
        parse_record(sv->data, off, &fresh);
        fresh.bag = dst->bag;
        fresh.slot = dst->slot;
        *dst = fresh;
        n++;
    }
    return n;
}
