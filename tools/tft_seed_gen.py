#!/usr/bin/env python3
"""TFT 出廠預置打包器：project `data/tft/*.json` → `nc_tft_seed.c/.h`。

為什麼有呢支工具：
    TFT 驅動嘅唯一 runtime 來源係 cache `/data/cache/tft.ncst`（firmware 唔內嵌 driver
    pack、冇 fallback）；`/data/tft/<ID>.json` 係來源，boot 時由 `tft_cache` 掃描／merge
    打包成 cache。但「燒錄時預先放一份去 FAT 來源」係用家要嘅——project 的
    `data/tft/` 就係出廠預置：build 時嵌成 seed 表，每次開機缺檔就由 `main.c` 補去
    `/data/tft/<name>.json`（缺檔才寫，唔覆蓋用戶改過嘅檔；刪咗 reboot 會補回）。

    ⚠ 呢個唔係 runtime fallback：seed 只會寫落 FAT 來源；之後 boot 打包 cache，
    loader 只讀 cache。

用法（main/CMakeLists 會自動叫）：
    python3 tools/tft_seed_gen.py --dir <project>/data/tft --out <build>/tft_seed
    （--dir 唔存在＝0 個 seed，照出空表）
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

NAME_RE = re.compile(r"^[A-Za-z0-9_-]{1,23}$")
JSON_MAX = 16 * 1024


def c_ident(s: str) -> str:
    return re.sub(r"[^0-9A-Za-z_]", "_", s)


def c_string(s: str) -> str:
    out = ['"']
    for ch in s:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")     # 保留（1 byte）；唔好靜默丟，否則 _len 會長過 C string
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 0x20:
            out.append(f"\\x{ord(ch):02x}")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dir", default="", help="project data/tft 目錄（可以唔存在）")
    ap.add_argument("--out", required=True, help="輸出目錄（生成 nc_tft_seed.c/.h）")
    args = ap.parse_args(argv)

    d = Path(args.dir) if args.dir else None
    files = sorted(d.glob("*.json")) if d is not None and d.is_dir() else []

    seeds: list[tuple[str, str]] = []
    seen: set[str] = set()
    for p in files:
        name = p.stem
        if not NAME_RE.fullmatch(name):
            print(f"tft_seed_gen: {p.name}：檔名只准英數／底線／減號、1..23 字元",
                  file=sys.stderr)
            return 1
        key = name.lower()
        if key in seen:
            print(f"tft_seed_gen: 重複 seed 名 {name}", file=sys.stderr)
            return 1
        seen.add(key)
        try:
            raw = p.read_bytes()
        except OSError as e:
            print(f"tft_seed_gen: 讀唔到 {p}：{e}", file=sys.stderr)
            return 1
        if len(raw) > JSON_MAX:
            print(f"tft_seed_gen: {p.name} 太大（{len(raw)} B > {JSON_MAX}）",
                  file=sys.stderr)
            return 1
        # 統一 LF：working tree 可能係 CRLF（Windows core.autocrlf）；C string 會將
        # `\r` 吃掉，如果 `_len` 用未 normalize 嘅 length 就會長過 C string → seed_bytes
        # 越界讀（2026-12-17 T10 捉到）。所以 normalize 之後先算 JSON／`_len`／C string。
        text = raw.decode("utf-8").replace("\r\n", "\n").replace("\r", "\n")
        try:
            json.loads(text)
        except (UnicodeDecodeError, json.JSONDecodeError) as e:
            print(f"tft_seed_gen: {p.name} 不是合法 JSON：{e}", file=sys.stderr)
            return 1
        seeds.append((name, text))

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "nc_tft_seed.h").write_text(
        "// 生成物（tools/tft_seed_gen.py）：唔好手改。\n"
        "#pragma once\n#include <stddef.h>\n\n"
        "typedef struct {\n    const char *name;\n    const char *json;\n    unsigned len;\n"
        "} nc_tft_seed_t;\n\n"
        "// project data/tft 的出廠 seed（0 個＝空表）；main.c seed 去 /data/tft/<name>.json。\n"
        "const nc_tft_seed_t *nc_tft_seeds_all(size_t *n);\n",
        encoding="utf-8")

    lines = ["// 生成物（tools/tft_seed_gen.py）：唔好手改。",
             '#include "nc_tft_seed.h"', ""]
    for i, (name, text) in enumerate(seeds):
        var = f"s_seed_{i}_{c_ident(name)}"
        lines.append(f"static const char {var}[] = {c_string(text)};")
        lines.append(f"static const unsigned {var}_len = {len(text.encode('utf-8'))}u;")
        lines.append("")
    lines.append("static const nc_tft_seed_t s_seeds[] = {")
    for i, (name, _) in enumerate(seeds):
        var = f"s_seed_{i}_{c_ident(name)}"
        lines.append(f'    {{ "{name}", {var}, {var}_len }},')
    if not seeds:
        lines.append("    { 0, 0, 0 },   // 佔位：C 唔准空 array")
    lines.append("};")
    lines.append("")
    lines.append("const nc_tft_seed_t *nc_tft_seeds_all(size_t *n)")
    lines.append("{")
    lines.append("    if (n != NULL) {")
    lines.append("        *n = " + (str(len(seeds)) if seeds else "0") + ";")
    lines.append("    }")
    lines.append("    return s_seeds;")
    lines.append("}")
    (out / "nc_tft_seed.c").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"tft_seed_gen: {len(seeds)} seed(s) → {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
