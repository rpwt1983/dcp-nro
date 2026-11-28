"""用系统字体渲染 24x24 点阵字库（libnx 无字体，必须自带）。

输出：source/font_gen.h
  - DCP_GLYPHS[]：按 Unicode 码点升序的 {码点, 位图偏移}
  - DCP_FONT_BITS[]：1bpp 位图，每字 24 行 × 3 字节 = 72 字节
字符集 = charset.txt（数据表里出现的字） + ASCII + 界面固定文案。
"""
import os
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "source", "font_gen.h")
CHARSET = os.path.join(HERE, "charset.txt")

SIZE = 24
FONT_PATH = r"C:\Windows\Fonts\simhei.ttf"

UI_TEXT = (
    "龙之皇冠 存档修改器 角色 行囊 装备 编辑 保存 返回 选择 取消 物品 品质 攻击 耐久 条件 元素 词条 "
    "玩家 伙伴 当前穿戴 空 最大 还原 本页 已 载入 失败 成功 写入 处 副本 没有 可 用 的 修改 "
    "格 件 套 共 第 页 上下 移动 确认 退出 文件 浏览器 目录 路径 读取 存储 卡 "
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    "（）()[]【】<>+-/*=.,:;!?%#@&_|~^ 　"
)


def collect_chars():
    chars = set(UI_TEXT)
    if os.path.isfile(CHARSET):
        with open(CHARSET, encoding="utf-8") as f:
            chars.update(f.read())
    # 去掉换行等控制字符
    return sorted(c for c in chars if c.isprintable() or c == " ")


def render(ch, font):
    img = Image.new("L", (SIZE, SIZE), 0)
    d = ImageDraw.Draw(img)
    bbox = d.textbbox((0, 0), ch, font=font)
    w = bbox[2] - bbox[0]
    h = bbox[3] - bbox[1]
    x = (SIZE - w) // 2 - bbox[0]
    y = (SIZE - h) // 2 - bbox[1]
    d.text((x, y), ch, font=font, fill=255)
    return img


def to_bits(img):
    """24x24 -> 72 字节（每行 3 字节，MSB 在前）。"""
    out = bytearray()
    px = img.load()
    for y in range(SIZE):
        row = bytearray(3)
        for x in range(SIZE):
            if px[x, y] > 110:
                row[x // 8] |= 0x80 >> (x % 8)
        out.extend(row)
    return bytes(out)


def c_bytes(data):
    lines = []
    for i in range(0, len(data), 24):
        lines.append("    " + ",".join("0x%02X" % b for b in data[i:i + 24]) + ",")
    return "\n".join(lines)


def main():
    chars = collect_chars()
    font = ImageFont.truetype(FONT_PATH, SIZE - 2)
    bits = bytearray()
    entries = []
    for ch in chars:
        entries.append((ord(ch), len(bits) // 72))
        bits.extend(to_bits(render(ch, font)))

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as fh:
        fh.write("/* 自动生成，勿手改：python tools/gen_font.py */\n")
        fh.write("#ifndef DCP_FONT_GEN_H\n#define DCP_FONT_GEN_H\n\n")
        fh.write("#define DCP_FONT_W %d\n#define DCP_FONT_H %d\n" % (SIZE, SIZE))
        fh.write("#define DCP_FONT_BYTES_PER_GLYPH %d\n\n" % (SIZE * 3))
        fh.write("typedef struct { unsigned int cp; unsigned int index; } DcpGlyph;\n\n")

        fh.write("static const DcpGlyph DCP_GLYPHS[] = {\n")
        for cp, idx in entries:
            fh.write("    {0x%04X, %d},\n" % (cp, idx))
        fh.write("};\n")
        fh.write("static const int DCP_GLYPH_COUNT = %d;\n\n" % len(entries))

        fh.write("static const unsigned char DCP_FONT_BITS[] = {\n")
        fh.write(c_bytes(bits))
        fh.write("\n};\n\n#endif\n")

    print("font_gen.h: %d 字 × %d 字节 = %.1f KB 位图, 文件 %.1f KB"
          % (len(entries), SIZE * 3, len(bits) / 1024.0,
             os.path.getsize(OUT) / 1024.0))


if __name__ == "__main__":
    main()
