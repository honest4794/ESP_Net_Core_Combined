"""以 Nightingale 指定版本產生獨立 catalog_effects.nce。外部原始碼只用於重建。"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import shutil
from subprocess import run
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SLAVE = "firmware/slave/src/slave_live_colorpicker.cpp"
SOURCE_SHA = "a9ad90f6afbcc1b58132d5b95d160306f263eddc543760db85784a5bb96da6c8"


def build(repo, em, dest):
    if hashlib.sha256((repo / SLAVE).read_bytes()).hexdigest() != SOURCE_SHA:
        raise ValueError("ColorPicker 分派表改動，請重新核對 gen.py 的來源範圍")
    if (em.parent / "libexec/llvm").is_dir() and not (em / "llvm").is_dir():
        em = em.parent / "libexec"
    llvm = em / "llvm/bin"
    sysroot = em / "cache/sysroot"
    if not (llvm / "wasm-ld").exists():
        raise ValueError("需要 Emscripten LLVM，請用 --emscripten 指定 libexec")
    src = repo / "firmware/shared"
    with TemporaryDirectory() as tmp:
        tmp = Path(tmp)

        def call(*args):
            run(
                args,
                check=True,
                cwd=tmp,
                env=dict(os.environ, N=str(repo), ROOT=str(ROOT)),
            )

        # 只在暫存副本縮小狀態表及修正 Rain 的巢狀借用，保留原 checkout。
        shutil.copytree(src / "include", tmp / "local/include")
        for folder in ["patterns", "lib", "storymode/support"]:
            shutil.copytree(
                src / "src" / folder,
                tmp / "local/src" / folder,
                ignore=shutil.ignore_patterns("*.json"),
            )
        for f in ["log_clock", "effect_utils", "palettes", "globals"]:
            shutil.copy(src / f"src/{f}.cpp", tmp / "local/src")
        for f in ["params.h", "extra.h", "runtime.cpp", "catalog.c"]:
            shutil.copy(HERE / f, tmp)
        for f in ["setup", "patch", "gen"]:
            call(sys.executable, HERE / f"{f}.py")
        sources = ["runtime.cpp", "guest.cpp"]
        for folder in [
            "",
            "patterns/",
            "lib/",
            "storymode/support/",
            "lib/lib_rgb/",
            "patterns/patterns_rgb/",
        ]:
            for path in sorted((tmp / "local/src" / folder).glob("*.cpp")):
                if folder == "patterns/" and path.stem not in (
                    "patterns_wled",
                    "patterns_wled_defaults",
                    "patterns_matrix",
                    "wled_playlist_audio",
                ):
                    continue
                if folder == "lib/" and path.stem not in ("lib_effects", "lib_led"):
                    continue
                if folder == "storymode/support/" and path.stem not in (
                    "storyMode_struct",
                    "storyMode_parameter",
                    "storyMode_timing",
                ):
                    continue
                if path.stem in ("independent_lightning", "plasma_combinations"):
                    continue
                sources.append(str(path.relative_to(tmp)))
        # 來源以模擬器的線性 RGB 算術建置。實體燈帶、Gamma 及輸出只由 Net Core 控制。
        target = [
            "--target=wasm32-unknown-emscripten",
            f"--sysroot={sysroot}",
            "-mcpu=mvp",
            "-Os",
            "-c",
        ]

        def compile_unit(file):
            obj = file.replace("/", "_") + ".o"
            includes = []
            for sub in ["wasm32-emscripten/noeh/", "wasm32-emscripten/", ""]:
                includes += ["-isystem", sysroot / f"include/{sub}c++/v1"]
            call(
                llvm / "clang++",
                *target,
                *includes,
                "-iwithsysroot/include/compat",
                "-std=c++17",
                "-fno-exceptions",
                "-fno-c++-static-destructors",
                "-fno-rtti",
                "-fno-threadsafe-statics",
                "-ffunction-sections",
                "-fdata-sections",
                "-DNUM_LEDS_RGB1=189",
                "-DSIMULATOR_BUILD=1",
                "-DDEBUG_ENABLED=0",
                "-I.",
                "-Ilocal/include",
                "-I",
                repo / "tools/effect_preview/wasm/shims",
                file,
                "-o",
                obj,
            )
            return obj

        with ThreadPoolExecutor(max_workers=5) as pool:
            objects = list(pool.map(compile_unit, sources))
        call(llvm / "clang", *target, "-I", HERE.parent, "catalog.c", "-o", "catalog.o")
        exports = [
            "nc_declare",
            "nc_bind",
            "nc_param",
            "nc_tick",
            "nc_init",
            "__data_end",
            "__heap_base",
            "__wasm_call_ctors",
        ]
        call(
            llvm / "wasm-ld",
            "--no-entry",
            "--stack-first",
            "--initial-memory=131072",
            "--max-memory=131072",
            "-z",
            "stack-size=12288",
            *["--export=" + k for k in exports],
            "--strip-all",
            "-L",
            sysroot / "lib/wasm32-emscripten",
            *sorted([*objects, "catalog.o"]),
            "-lc",
            "-lcompiler_rt",
            "-ldlmalloc",
            "-o",
            "linked.wasm",
        )
        # Emscripten libc 仍會帶入非 MVP 指令。避免跨函式內聯令 WAMR 8 KiB 堆疊溢位。
        call(
            em / "binaryen/bin/wasm-opt",
            "linked.wasm",
            "--enable-nontrapping-float-to-int",
            "--enable-bulk-memory",
            "--enable-sign-ext",
            "--signext-lowering",
            "--llvm-nontrapping-fptoint-lowering",
            "--llvm-memory-copy-fill-lowering",
            "-o",
            "catalog.wasm",
        )
        # WAMR 會自動執行這個保留的 export。重播須由 nc_tick 唯一負責重建初始狀態。
        wasm = tmp / "catalog.wasm"
        data = wasm.read_bytes()
        key = b"\x11__wasm_call_ctors\0"
        if data.count(key) != 1:
            raise ValueError("WASM constructor export 不符")
        wasm.write_bytes(data.replace(key, b"\x11__ncfx_call_ctors\0"))
        call(
            "node",
            "-e",
            """const w=new WebAssembly.Module(require('fs').readFileSync('catalog.wasm'));
const e=new WebAssembly.Instance(w).exports;
if(WebAssembly.Module.imports(w).length || e.__heap_base.value>=80000 || e.__data_end.value-12288>51072)
  throw Error('NCE 記憶體或匯入不符');""",
        )
        dest.parent.mkdir(parents=True, exist_ok=True)
        call(
            sys.executable,
            ROOT / "tools/ncm.py",
            "pack",
            "--payload",
            "catalog.wasm",
            "--out",
            dest,
            "--abi",
            "2",
            "--kind",
            "effect",
            "--core",
            "-2",
            "--stack",
            "12288",
            "--mem",
            "131072",
            "--budget-us",
            "10000",
            "--layer",
            "4",
            "--px",
            "189",
        )


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("source", type=Path)
    ap.add_argument(
        "--emscripten",
        type=Path,
        default=Path(shutil.which("em++") or "em++").resolve().parent,
    )
    ap.add_argument(
        "--out", type=Path, default=ROOT / "modules/out/catalog_effects.nce"
    )
    args = ap.parse_args()
    build(args.source.resolve(), args.emscripten.resolve(), args.out.resolve())
