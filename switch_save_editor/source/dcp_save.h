/*
 * dcp_save.h —— SAVE0.DAT 解析（Switch 版）
 *
 * 与 dc_save_editor.py / SaveData.java 逐字段对应，PC/安卓/Switch 存档同格式。
 *
 * 装备记录 0x54 字节：
 *   +0x00..0x3F  8 个词条槽（u16 id / u16 pad / f32 value）
 *   +0x40 u32 flags（低 16 位 = 物品 ID；bit25-28 = 词条数量）
 *   +0x44 u32 当前耐久   +0x48 u32 最大耐久
 *   +0x4C 0x00 +0x4D 0x01  +0x4E 条件  +0x4F 元素
 *   +0x50 最小攻击  +0x51 最大攻击  +0x52 0xFF  +0x53 品质
 *
 * 行囊：9 套 × 10 格，记录起点 = 角色记录起点 + 0x248 + bag*0x354 + slot*0x54
 */
#ifndef DCP_SAVE_H
#define DCP_SAVE_H

#include <stdint.h>
#include <stdbool.h>

#define DCP_REC                 0x54
#define DCP_BLOCK               0x21D0
#define DCP_PLAYER_BASE         0xA608
#define DCP_PLAYER_SLOTS        16
#define DCP_REC_NAME_OFFSET     0x208
#define DCP_F_CLASS             0xF7
#define DCP_F_LEVEL             0xF6

#define DCP_BAG_CONFIG_COUNT    9
#define DCP_BAG_CONFIG_STRIDE   0x354
#define DCP_BAG_SLOT_COUNT      10
#define DCP_BAG_REC_BASE        0x248

#define DCP_ITEM_ID_MIN         0x00BB
#define DCP_ITEM_ID_MAX         0x01E8
#define DCP_CONSUMABLE_ID       0x0070

#define DCP_NAME_MAX            32

extern const char *DCP_CLASS_NAMES[6];
extern const char *DCP_QUALITY_NAMES[6];
extern const char *DCP_ELEM_NAMES[4];

typedef struct {
    uint16_t id;
    uint16_t pad;
    float    val;
} DcpAffix;

typedef struct {
    int      offset;          /* 记录起点绝对偏移 */
    DcpAffix slots[8];
    uint32_t flags;
    uint32_t dur;
    uint32_t maxdur;
    uint8_t  cond;
    uint8_t  elem;
    uint8_t  atk_min;
    uint8_t  atk_max;
    uint8_t  quality;
    int      bag;             /* -1 = 不在行囊里 */
    int      slot;            /* -1 = 不在行囊里 */
    bool     used;
} DcpItem;

typedef struct {
    char       name[DCP_NAME_MAX];
    int        name_offset;
    int        rec_offset;
    bool       is_player;
    int        cls;
    int        level;
    DcpItem    bags[DCP_BAG_CONFIG_COUNT][DCP_BAG_SLOT_COUNT];
    bool       bag_used[DCP_BAG_CONFIG_COUNT][DCP_BAG_SLOT_COUNT];
} DcpBlock;

typedef struct {
    char     name[DCP_NAME_MAX];
    bool     is_player;
    int      cls;
    int      level;
    int      block_count;
    int      block_cap;
    DcpBlock *blocks;
} DcpChar;

typedef struct {
    uint8_t *data;
    long     size;
    DcpChar *chars;
    int      char_count;
    int      char_cap;
} DcpSave;

/* 载入/释放：返回 false 表示不是有效存档 */
bool dcp_load(DcpSave *sv, const uint8_t *raw, long size);
void dcp_free(DcpSave *sv);

bool dcp_verify_crc(const DcpSave *sv);
void dcp_fix_crc(DcpSave *sv);

/* 统计行囊里可编辑的装备数 */
int dcp_bag_equip_count(const DcpBlock *b, int bag);

/* 取行囊第 slot 格（空格返回 NULL） */
DcpItem *dcp_bag_item(DcpBlock *b, int bag, int slot);

/* 写回一件装备（含同角色各副本的同格记录），返回写入处数 */
int dcp_write_item(DcpSave *sv, DcpChar *ch, const DcpItem *edited);

/* 还原本页：从快照恢复该装备，返回还原处数 */
int dcp_restore_item(DcpSave *sv, DcpChar *ch, const DcpItem *target,
                     const uint8_t *snapshot);

/* 小工具 */
uint16_t dcp_u16(const uint8_t *p);
uint32_t dcp_u32(const uint8_t *p);
float    dcp_f32(const uint8_t *p);
void     dcp_put_u16(uint8_t *p, uint16_t v);
void     dcp_put_u32(uint8_t *p, uint32_t v);
void     dcp_put_f32(uint8_t *p, float v);

#endif /* DCP_SAVE_H */
