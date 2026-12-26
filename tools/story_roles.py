"""夜鶯演出逐板展開。只有 pixel/ 內的檔案由裝置直接執行。"""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import zipfile
from story_cross import integer, project, require, resolve
from story_nce import HERE, demo_assets

LIB = HERE / "library"


def read(name):
    return json.loads((LIB / (name + ".json")).read_text())


def frame(ms):
    return (integer(ms, 0, 2**32 - 1) + 19) // 20


def positions(output, config):
    """先按完整實體接線算 offset，缺席的 optional 通道不會移動其他燈。"""
    if output["kind"] != "rgb" or config is None:
        return None
    start = 0
    lanes = {}
    for lane in config["rgb"]:
        count = integer(lane["count"], 1)
        require(lane["slot"] not in lanes, "重複輸出")
        lanes[lane["slot"]] = (start, count)
        start += count
    ranges = []
    for part in output.get("members", [output]):
        slot = part["slot"]
        if slot not in lanes:
            if part.get("optional", output.get("optional", False)):
                continue
            raise ValueError(f"S{config['slave_id']} 缺少 {slot}")
        base, size = lanes[slot]
        first = integer(part.get("start", 0))
        count = integer(part.get("count", size - first), 1)
        if first >= size and part.get("optional", output.get("optional", False)):
            continue
        if part.get("countLimit"):
            count = min(count, size - first)
        require(
            count > 0 and first + count <= size,
            f"S{config['slave_id']} {slot} 範圍不符",
        )
        ranges.append((base + first, base + first + count))
    return ranges


def phases(doc, sid):
    # 時基及完成事件須留給執行器，null 代表本板不進入此轉場。
    def transition(edge):
        edge = edge.copy()
        for field in ("atMs", "afterMs"):
            if field not in edge:
                continue
            value = edge[field]
            if isinstance(value, list):
                value = value[sid - 1]
                edge[field] = value
            if value == "duration":
                value = doc["durationMs"] or None
            edge[field[:-2] + "Frame"] = frame(value) if value is not None else None
        return edge

    result = []
    for phase in doc.get("phases", []):
        item = transition(phase)
        if "transitions" in item:
            item["transitions"] = [transition(edge) for edge in item["transitions"]]
        result.append(item)
    return result


def roles(doc, configs):
    require(
        doc["schemaVersion"] == 2 and doc["composition"]["mode"] == "ordered_replace",
        "未知演出結構",
    )
    boards = {}
    for order, track in enumerate(doc["tracks"]):
        sid = integer(track["slaveId"], 1, 20)
        config = configs.get(sid)
        if sid not in boards:
            boards[sid] = dict(
                version=1,
                source=doc["storyKey"],
                mode=doc["modeType"],
                id=doc["modeId"],
                sid=sid,
                frameMs=20,
                durationMs=doc["durationMs"],
                maxF=frame(doc["durationMs"]) or None,
                phases=phases(doc, sid),
                composition=doc["composition"],
                groups=[],
                tracks=[],
                unmapped=[],
            )
        role = boards[sid]
        output = track["output"]
        if "ref" in output:
            output = doc["outputs"][output["ref"]]
        item = {
            k: v for k, v in track.items() if k not in ("slaveId", "output", "clips")
        }
        item.update(order=order, target=output, clips=[])
        try:
            ranges = positions(output, config)
        except ValueError as exc:
            role["unmapped"].append(dict(track=order, reason=str(exc)))
            ranges = None
        if ranges is not None:
            if ranges:
                gid = len(role["groups"]) + 1
                item["group"] = f"g{gid}"
                role["groups"].append(
                    dict(
                        id=gid,
                        name=item["group"],
                        sel=[dict(type="ws2812", sel=f"{a}:{b}") for a, b in ranges],
                    )
                )
            else:
                item["optionalAbsent"] = True
        for clip in resolve(doc, track):
            # 缺 atMs 的片段可能等候上一段完成，不能假設從零開始。
            if "atMs" in clip:
                clip["firstFrame"] = frame(clip["atMs"])
                if "durationMs" in clip:
                    clip["endFrame"] = frame(clip["atMs"] + clip["durationMs"])
            item["clips"].append(clip)
        role["tracks"].append(item)
    for role in boards.values():
        role["tracks"].sort(key=lambda t: (t.get("layer", 0), t["order"]))
    return boards


def intervals(track, begin, end):
    when = track.get("when")
    if not when:
        yield begin, end
        return
    require(
        set(when) == {"clock", "periodMs", "windows"} and when["clock"] == "show",
        "不支援此視窗",
    )
    period = integer(when["periodMs"], 1)
    for offset in range(0, end, period):
        for a, b in when["windows"]:
            require(0 <= a < b <= period, "無效時間視窗")
            lo, hi = max(begin, offset + a), min(end, offset + b)
            if lo < hi:
                yield lo, hi


def develop(role, config):
    """編譯所有 RGB 線路。把反覆覆蓋的視窗切成不重疊片段，避免每幀合成圖層。"""
    require(
        role["source"] == "develop" and role["mode"] == "led" and not role["unmapped"],
        "只接受可配對的 LED develop",
    )
    sid = role["sid"]
    end = role["durationMs"]
    wait = next(p for p in role["phases"] if p["id"] == "wait")
    (begin,) = [e["atMs"] for e in wait["transitions"] if e["next"] == "run"]
    layers = defaultdict(list)
    for t in role["tracks"]:
        o = t["target"]
        if o["kind"] != "rgb" or t.get("optionalAbsent"):
            continue
        (clip,) = t["clips"]
        effect = clip["effect"]
        require(
            set(clip) <= {"clock", "onEnd", "effect"}
            and clip.get("onEnd") == "continue",
            "不支援的片段政策",
        )
        if t["phase"] in ("init", "end"):
            require(effect["key"] == "RGB Off", "預置並非熄燈")
            if t["phase"] == "init":
                for member in o.get("members", [o]):
                    layers[member["slot"]].insert(0, (0, end, effect, None))
            continue
        require(
            t["phase"] == "run" and "slot" in o and not o.get("start"), "未支援軌道"
        )
        for a, b in intervals(t, begin, end):
            layers[o["slot"]].append((a, b, effect, o.get("count")))
    tracks = []
    for lane in config["rgb"]:
        slot = lane["slot"]
        spans = layers[slot]
        require(spans and spans[0][0:2] == (0, end), f"{slot} 缺初始化")
        boundaries = sorted({v for span in spans for v in span[:2]})
        clips = []
        for a, b in zip(boundaries, boundaries[1:]):
            _, _, effect, count = next(s for s in reversed(spans) if s[0] <= a < s[1])
            if count is not None and count < lane["count"]:
                require(
                    effect["key"] == "RGB SpecificColorPattern" and len(spans) == 2,
                    "局部輸出不符",
                )
                p = effect["params"]
                pad = lane["count"] - count
                effect = dict(
                    key=effect["key"],
                    params=dict(
                        p,
                        ledPatternKeys=p["ledPatternKeys"] + ["off"] * pad,
                        overrideColors=p["overrideColors"] + ["#000000"] * pad,
                    ),
                )
            if clips and clips[-1]["effect"] == effect:
                clips[-1]["durationMs"] += b - a
            else:
                clips.append(
                    dict(
                        atMs=a,
                        durationMs=b - a,
                        clock="show",
                        onEnd="off",
                        effect=effect,
                    )
                )
        tracks.append(
            dict(slaveId=sid, output=dict(kind="rgb", slot=slot), clips=clips)
        )
    # 原 ID 0 是 Net Core 保留值。只發布一個模式，以本地 1 對應原鍵。
    story = dict(storyKey="develop_rgb", modeId=1, durationMs=end, participants=[sid])
    gain = integer(
        (config["brightness"] * role["composition"]["rgbBrightnessPercent"] + 50)
        // 100,
        0,
        255,
    )
    return project(story, dict(config, brightness=gain), tracks)


def configs():
    return {
        row["slaveId"]: read("config/slave" + str(row["slaveId"]))
        for row in read("config/project")["slaves"]
    }


def develop_assets():
    config = configs()
    boards = roles(read("master/led/develop"), config)
    return {
        f"slave{sid}/pixel/{key}": (
            json.dumps(value, separators=(",", ":")) + "\n"
        ).encode()
        for sid, role in boards.items()
        for key, value in develop(role, config[sid]).items()
    }


def export(path):
    require(not path.exists(), "不覆寫現有演出")
    import tempfile

    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        dest = Path(tmp) / "show.zip"
        compile_archive(dest)
        dest.rename(path)


def compile_archive(path):
    config = configs()
    index = read("index")

    def write(name, value):
        archive.writestr(
            name + ".json", json.dumps(value, ensure_ascii=False, separators=(",", ":"))
        )

    with zipfile.ZipFile(path, "x", zipfile.ZIP_DEFLATED) as archive:
        for cue in sorted((LIB / "cues").glob("*.json")):
            archive.write(cue, "cues/" + cue.name)
        for sid, cfg in config.items():
            write(f"config/slave{sid}", cfg)

        write("normal", read("normal"))
        summary = {}
        for name, info in index["modes"].items():
            doc = read(name)
            wired = config if name.startswith("master/") else {}
            boards = roles(doc, wired)
            summary[name] = dict(
                roles=sorted(boards),
                unmapped={s: r["unmapped"] for s, r in boards.items() if r["unmapped"]},
                unbound=sorted(boards.keys() - wired.keys()),
                tracks=sum(len(r["tracks"]) for r in boards.values()),
                clips=sum(
                    len(t["clips"]) for r in boards.values() for t in r["tracks"]
                ),
            )
            for sid, role in boards.items():
                write(f"{name}/slave{sid}/timeline", role)
        write("index", dict(deployable=False, shows=summary))
        for name, assets in [
            ("develop_rgb", develop_assets()),
            ("standalone_demo", demo_assets()),
        ]:
            for file, data in assets.items():
                archive.writestr("pixel_exports/" + name + "/" + file, data)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("output", type=Path)
    export(ap.parse_args().output)
