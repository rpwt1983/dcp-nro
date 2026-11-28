"""把词条表/物品表转成 C 头文件（Switch nro 用，避免运行时解析 JSON）。

输出：source/tables_gen.h
  - 按 ID 升序的 {id, name} 数组，二分查找
  - 同时导出用到的字符集合（交给 gen_font.py 生成点阵字库）
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.abspath(os.path.join(HERE, "..", ".."))
OUT = os.path.join(HERE, "..", "source", "tables_gen.h")

AFFIX = os.path.join(TOOLS, "affix_final.json")
EQUIP = os.path.join(TOOLS, "equip_final.json")


def load(path):
    with open(path, encoding="utf-8") as f:
        raw = json.load(f)
    return {int(k): v for k, v in raw.items()}


def c_string(s):
    out = []
    for ch in s:
        o = ord(ch)
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif 0x20 <= o < 0x7F:
            out.append(ch)
        else:
            # UTF-8 字节转义，保证源文件编码无关
            for b in ch.encode("utf-8"):
                out.append("\\x%02X" % b)
            # 防止 \x 转义吃掉后续字符
            out.append('""')
    return '"' + "".join(out) + '"'


def sort_key(name):
    """按 GB2312 编码排序：一级汉字表本身就是拼音序，比 Unicode 码点更接近用户预期。"""
    try:
        return name.encode("gb2312")
    except UnicodeEncodeError:
        return name.encode("utf-8")


def emit(fh, name, table):
    ids = sorted(table)
    fh.write("static const DcpEntry %s[] = {\n" % name)
    for i in ids:
        fh.write("    {%d, %s},\n" % (i, c_string(table[i])))
    fh.write("};\n")
    fh.write("static const int %s_count = %d;\n" % (name, len(ids)))

    # UI 显示顺序：按名称（GB2312 拼音序）排，元素是上面数组的下标。
    # 查找仍用按 ID 有序的 %s[]（二分），两者互不影响。
    order = sorted(range(len(ids)), key=lambda k: (sort_key(table[ids[k]]), ids[k]))
    fh.write("static const unsigned short %s_ORDER[] = {\n" % name)
    for k, idx in enumerate(order):
        fh.write("%d," % idx)
        if (k + 1) % 24 == 0:
            fh.write("\n")
    fh.write("\n};\n\n")


def main():
    affix = load(AFFIX)
    equip = load(EQUIP)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)

    with open(OUT, "w", encoding="utf-8") as fh:
        fh.write("/* 自动生成，勿手改：python tools/gen_tables.py */\n")
        fh.write("#ifndef DCP_TABLES_GEN_H\n#define DCP_TABLES_GEN_H\n\n")
        fh.write("typedef struct { unsigned short id; const char *name; } DcpEntry;\n\n")
        emit(fh, "DCP_AFFIX", affix)
        emit(fh, "DCP_EQUIP", equip)
        fh.write("#endif\n")

    # 统计字符集（供字库脚本使用）
    chars = set()
    for t in (affix, equip):
        for v in t.values():
            chars.update(v)
    charset_path = os.path.join(HERE, "charset.txt")
    with open(charset_path, "w", encoding="utf-8") as fh:
        fh.write("".join(sorted(chars)))

    print("tables_gen.h: %d 词条 + %d 物品 -> %.1f KB"
          % (len(affix), len(equip), os.path.getsize(OUT) / 1024.0))
    print("字符集: %d 个不同字符 -> %s" % (len(chars), charset_path))


if __name__ == "__main__":
    main()
