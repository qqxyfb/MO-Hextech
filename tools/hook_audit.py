#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""hook_audit.py - 扩展 DLL 的 Syringe hook 审计工具 (Windows / Python 3.9+)

用途
  1) 从 C/C++ 源码里提取 hook 声明 (Starfall 风格 DEFINE_HOOK / MOEE 风格 SYHOOK 表)
  2) 校验每条 hook 的落点在目标 gamemd.exe 上是否落在完整指令边界
     (落点错位 = 二进制不匹配 = 运行期崩溃, 这是换壳/重打包版本最典型的坑)
  3) 两个扩展之间做地址/区间冲突 diff (Syringe 对同一地址只保留最后一条 hook,
     后加载者静默覆盖先加载者, 表现为"某功能莫名失效")

用法
  python tools/hook_audit.py --gamemd "F:/program Flie/Mental Omega/gamemd.exe" \
      --sf H:/agent/MO-Hextech/third_party/starfall --moe H:/agent/MO-Hextech/third_party/moee

  python tools/hook_audit.py --gamemd ... --sf ... --moe ... --csv hooks.csv

依赖: capstone (pip install capstone)。缺省路径按本机布局给出, 换机器用参数覆盖。
"""

import argparse
import csv
import glob
import os
import re
import struct
import sys

try:
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
except ImportError:
    sys.exit("需要 capstone: python -m pip install capstone")


# ---------------------------------------------------------------- PE 读取
class PE:
    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read()
        d = self.data
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        self.image_base = struct.unpack_from("<I", d, pe + 24 + 28)[0]
        nsec = struct.unpack_from("<H", d, pe + 6)[0]
        opt = struct.unpack_from("<H", d, pe + 20)[0]
        so = pe + 24 + opt
        self.sections = []
        for i in range(nsec):
            o = so + i * 40
            name = d[o:o + 8].rstrip(b"\0").decode("latin1", "replace")
            vs, va, rs, ro = struct.unpack_from("<IIII", d, o + 8)
            self.sections.append((name, va, vs, rs, ro))
        self.last_section_end = max(ro + rs for _, _, _, rs, ro in self.sections)

    def va_to_off(self, va):
        rva = va - self.image_base
        for _, sva, vs, rs, ro in self.sections:
            if sva <= rva < sva + max(vs, rs) and rva - sva < rs:
                return ro + (rva - sva)
        return None

    @property
    def overlay_size(self):
        return len(self.data) - self.last_section_end


# ---------------------------------------------------------------- 源码扫描
SF_RE = re.compile(
    r"DEFINE_HOOK(?:_AGAIN)?\(\s*(0x[0-9A-Fa-f]+)\s*,\s*([A-Za-z0-9_]+)\s*,\s*(\d+)\s*\)")
MOE_RE = re.compile(
    r'SYHOOK\(\s*(0x[0-9A-Fa-f]+)u?\s*,\s*(\d+)u?\s*,\s*"([^"]*)"')


def scan_starfall(root):
    """DEFINE_HOOK(hook_addr, name, size) 形式, 地址/长度单位为字节。"""
    out = []
    pats = ("src/**/*.cpp", "src/**/*.h", "src/**/*.inc",
            "modules/**/*.cpp", "modules/**/*.h", "modules/**/*.inc")
    for pat in pats:
        for f in glob.glob(os.path.join(root, pat), recursive=True):
            text = open(f, encoding="utf-8", errors="ignore").read()
            for m in SF_RE.finditer(text):
                rel = os.path.relpath(f, root).replace("\\", "/")
                out.append({"owner": "starfall", "addr": int(m.group(1), 16),
                            "size": int(m.group(3)), "name": m.group(2), "file": rel})
    return out


def scan_moee(root):
    """MOEE 在 src/core/SyringeHooks.cpp 里用手写表声明, {addr, size, 导出名}。"""
    out = []
    target = os.path.join(root, "src", "core", "SyringeHooks.cpp")
    if not os.path.exists(target):
        return out
    text = open(target, encoding="utf-8", errors="ignore").read()
    for m in MOE_RE.finditer(text):
        out.append({"owner": "moee", "addr": int(m.group(1), 16),
                    "size": int(m.group(2)), "name": m.group(3),
                    "file": "src/core/SyringeHooks.cpp"})
    return out


# ---------------------------------------------------------------- 落点校验
def verify(pe, hooks):
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    ok, bad = 0, []
    for h in hooks:
        off = pe.va_to_off(h["addr"])
        if off is None:
            bad.append((h, "地址不在任何节的可读范围内"))
            continue
        consumed, ins = 0, []
        for i in md.disasm(pe.data[off:off + h["size"] + 8], h["addr"]):
            if consumed + i.size > h["size"]:
                break
            consumed += i.size
            ins.append(i)
        if consumed == h["size"] and ins:
            ok += 1
        else:
            text = " | ".join(f"{i.mnemonic} {i.op_str}" for i in ins[:3])
            bad.append((h, f"覆盖 {consumed}/{h['size']} 字节: {text or '无法解码'}"))
    return ok, bad


# ---------------------------------------------------------------- 冲突 diff
def diff(a, b):
    """返回 (同地址冲突, 区间重叠冲突)。Syringe 同址时后加载者覆盖先加载者。"""
    same, overlap = [], []
    b_by_addr = {}
    for h in b:
        b_by_addr.setdefault(h["addr"], []).append(h)
    for h in a:
        for o in b_by_addr.get(h["addr"], []):
            same.append((h, o))
    for h in a:
        for o in b:
            if h["addr"] == o["addr"]:
                continue
            lo = max(h["addr"], o["addr"])
            hi = min(h["addr"] + h["size"], o["addr"] + o["size"])
            if lo < hi:
                overlap.append((h, o))
    return same, overlap


# ---------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--gamemd", required=True)
    ap.add_argument("--sf", default="", help="starfall 仓库根目录")
    ap.add_argument("--moe", default="", help="MO_ExperienceEnhancements 仓库根目录")
    ap.add_argument("--csv", default="", help="导出 hook 明细 csv")
    args = ap.parse_args()

    pe = PE(args.gamemd)
    print(f"目标: {args.gamemd}")
    print(f"  ImageBase=0x{pe.image_base:08X}  节数={len(pe.sections)}  "
          f"附加数据={pe.overlay_size} 字节")
    crc = None
    try:
        import zlib
        crc = zlib.crc32(pe.data) & 0xFFFFFFFF
        print(f"  整文件 CRC32=0x{crc:08X}  (Starfall 握手期望 0x54CC0A13; "
              f"不等不代表不兼容, 见落点校验结果)")
    except Exception:
        pass

    groups = []
    if args.moe:
        groups.append(("MOEE", scan_moee(args.moe)))
    if args.sf:
        groups.append(("Starfall", scan_starfall(args.sf)))

    all_hooks = []
    for label, hooks in groups:
        if not hooks:
            print(f"\n[{label}] 未找到 hook 声明")
            continue
        ok, bad = verify(pe, hooks)
        pct = ok * 100 // len(hooks)
        flag = "OK" if not bad else "!! 需要处理"
        print(f"\n[{label}] {len(hooks)} 条 hook, 落点合法 {ok} 条 ({pct}%)  {flag}")
        for h, why in bad[:20]:
            print(f"   X 0x{h['addr']:08X} size={h['size']} {h['name']} :: {why}")
        all_hooks.extend(hooks)

    if len(groups) == 2:
        sf, moe = groups[1][1], groups[0][1]
        same, overlap = diff(sf, moe)
        print(f"\n[冲突] 同地址 {len(same)} 处, 区间重叠 {len(overlap)} 处")
        for h, o in same:
            print(f"   = 0x{h['addr']:08X}  {h['name']}({h['file']})  vs  {o['name']}")
        for h, o in overlap[:20]:
            print(f"   ~ 0x{h['addr']:08X}+{h['size']} {h['name']}  vs  "
                  f"0x{o['addr']:08X}+{o['size']} {o['name']}")
        if not same and not overlap:
            print("   未发现地址级冲突 (功能级冲突仍需实机验证)")

    if args.csv:
        os.makedirs(os.path.dirname(os.path.abspath(args.csv)), exist_ok=True)
        with open(args.csv, "w", newline="", encoding="utf-8-sig") as f:
            w = csv.writer(f)
            w.writerow(["owner", "addr", "size", "name", "file"])
            for h in all_hooks:
                w.writerow([h["owner"], f"0x{h['addr']:08X}", h["size"],
                            h["name"], h["file"]])
        print(f"\n明细已写入 {args.csv}")


if __name__ == "__main__":
    main()
