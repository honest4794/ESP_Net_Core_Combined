#!/usr/bin/env python3
"""Host 工具共用的 JSON 排版入口（唯一實作仍然係 WebMaster formatting.py）。

為什麼要呢個 wrapper：
  · `ncportgen.py`／`sync_*_presets.py` 生成 `preset_*.json` 同 project 鏡像時，
    以前用 `json.dumps(indent=2)` → 唔係 WebMaster「摺得落就摺」格式，上板後
    用 WebMaster 開又要撳一次「格式化」。
  · formatting.py 係 server 唯一真相；呢度直接載入同一份，唔另抄一套。
  · 純 stdlib（formatting.py 只 import json）；唔會拉 FastAPI 入 build tool。
"""
from __future__ import annotations

import importlib.util
import sys
from pathlib import Path

_PATH = Path(__file__).resolve().parent.parent / "web_tools" / "webmaster" / "formatting.py"
_NAME = "nc_webmaster_formatting"


def _load():
    mod = sys.modules.get(_NAME)
    if mod is not None:
        return mod
    spec = importlib.util.spec_from_file_location(_NAME, _PATH)
    if spec is None or spec.loader is None:
        raise ImportError(f"找唔到 WebMaster formatter：{_PATH}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[_NAME] = mod
    spec.loader.exec_module(mod)
    return mod


_fmt = _load()

FormatError = _fmt.FormatError
MAX_INPUT = _fmt.MAX_INPUT
INLINE_MAX = _fmt.INLINE_MAX
INLINE_MIN_DEPTH = _fmt.INLINE_MIN_DEPTH
supports = _fmt.supports
format_text = _fmt.format_text
dump_json = _fmt.dump_json


def dumps(value, indent: int = 2, sort_keys: bool = False,
          inline_max: int = INLINE_MAX, min_depth: int = INLINE_MIN_DEPTH) -> str:
    """value → canonical JSON 文字（同 WebMaster 格式化結果一致，包尾換行）。"""
    return _fmt.dump_json(value, indent=indent, sort_keys=sort_keys,
                          inline_max=inline_max, min_depth=min_depth) + "\n"


def canonicalize_file(path: str | Path) -> bool:
    """把一個 .json 檔重排成 canonical；回 True = 有改。壞 JSON 會 raise FormatError。"""
    p = Path(path)
    old = p.read_text(encoding="utf-8")
    res = _fmt.format_text(str(p), old)
    if not res["changed"]:
        return False
    p.write_bytes(res["text"].encode("utf-8"))
    return True
