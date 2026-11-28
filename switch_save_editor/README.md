# 龙之皇冠 Pro 存档修改器（Switch homebrew nro）

在 Switch 上直接修改《龙之皇冠 Pro》存档的装备/词条，功能与桌面版、安卓版一致。

- 存档格式与 PC/安卓版完全相同（`SAVE0.DAT`，2157336 字节，头部 CRC32 + `DCSD`）
- 纯 C + libnx，**零额外依赖**（不用 SDL），1280×720 framebuffer 自绘 UI
- 中文点阵字库内置（24×24，731 字，从数据表里提取）

## 功能

| 页面 | 说明 |
|---|---|
| 文件浏览 | 从 SD 卡选择 `SAVE0.DAT`，支持目录进入/返回 |
| 角色列表 | 玩家/伙伴分组，显示职业、等级、行囊1 件数 |
| 行囊 | 9 套配置，各显示装备件数 |
| 装备栏 | 该套里的装备（格号/名称/品质/攻击/耐久/词条数） |
| 编辑 | 物品、品质、攻击、耐久、条件、元素、8 条词条 |

编辑页底部还有三个动作：**应用修改**、**词条全最大**、**还原本页**。

- 「词条全最大」只对非空词条生效：逐条判断 ID，是 `0` 或 `0xFFFF` 就直接跳过
- 「还原本页」按记录位置从快照恢复（字节级精确），不影响同一角色的其它装备

## 按键

| 键 | 作用 |
|---|---|
| 十字键 / 左摇杆 | 上下移动选择 |
| A | 确认 / 进入 / 执行 |
| B | 返回上一级 |
| 左右 | 调整数值（编辑页） |
| L / R | 列表翻页 |
| X | 保存到文件（重算 CRC32） |
| + | 退出 |

## 编译

### 方式 A：GitHub Actions（推荐，无需本机装工具链）

仓库里已带 `.github/workflows/build.yml`：

1. 把整个 `switch_save_editor/` 目录提交到一个 GitHub 仓库
2. Actions 会自动运行，用官方 `devkitpro/devkita64` 镜像编译
3. 在 Actions 运行记录的 Artifacts 里下载 `DragonCrownSaveEditor-nro`

### 方式 B：本地 devkitPro

需要 devkitPro 的 Switch 组件（devkitA64 + libnx）：

```bash
# 在 devkitPro 的 msys2 环境里
cd switch_save_editor
make -j4
```

产物：`DragonCrownSaveEditor.nro`，拷到 Switch SD 卡的 `switch/` 目录即可在 hbmenu 里运行。

## 目录结构

```
switch_save_editor/
├── Makefile                    devkitPro 标准 nro 模板
├── source/
│   ├── main.c                  页面状态机、按键、文件浏览、编辑
│   ├── dcp_save.c / .h         SAVE0.DAT 解析（角色/行囊/记录/CRC32）
│   ├── gfx.c / .h              framebuffer 绘制 + UTF-8 点阵渲染
│   ├── font_gen.h              自动生成：731 字 × 24×24 点阵
│   └── tables_gen.h            自动生成：689 词条 + 302 物品
├── data/icon.jpg               nro 图标（256×256）
├── tools/
│   ├── gen_tables.py           JSON 数据表 → tables_gen.h
│   └── gen_font.py             系统字体 → font_gen.h
└── .github/workflows/build.yml 云端编译
```

`font_gen.h` 和 `tables_gen.h` 已提交，**不需要**在 CI 里重新生成（`gen_font.py` 依赖 Windows 字体）。

重新生成（改了数据表之后，在 Windows 上）：

```bash
python tools/gen_tables.py
python tools/gen_font.py
```

## 存档位置

Switch 上存档通常在：

```
sdmc:/switch/dragons_crown_pro/savedata/.../SAVE0.DAT
```

程序启动时默认从 `sdmc:/switch` 开始浏览，可以逐级进入目录，也可以退到根目录。

## 已验证 / 未验证

**已验证**（在 PC 上用 C 逻辑等价实现 + Python 交叉核对）：

- 解析：PC 存档 45 角色 / 安卓存档 58 角色，等级、行囊件数、装备字段与 Python 版逐项一致
- 写回：品质/攻击/条件/元素/耐久/词条精确落盘，空槽不写脏值，CRC 重算正确
- 还原本页：本件逐字节恢复、相邻装备不受影响

**未验证**：

- nro 尚未编译（本机 devkitPro 下载被 Cloudflare 拦截），因此**没有真机运行验证**
- 中文点阵字库的实际显示效果、按键手感需要装机确认

## 改动前必读

- 程序会把 `SAVE0.DAT` 原文件覆盖写入（X 键）。**建议先自己备份一份**。
- 空槽的词条数值会被强制写成 0，这是有意为之（避免「空词条带 200」导致游戏读档异常）。
