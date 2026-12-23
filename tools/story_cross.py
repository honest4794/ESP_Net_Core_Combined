"""將夜鶯RGB 跨板演出轉為逐板 /pixel，唔改來源或裝置。"""
import argparse
import json
import re
import tempfile
from pathlib import Path

from show_upload import check_tree


def require(ok, message):
    if not ok:
        raise ValueError(message)


def integer(x, lo=0, hi=65535):
    require(type(x) is int and lo <= x <= hi, f"數值超出 {lo}..{hi}：{x!r}")
    return x


def frames(ms):
    require(integer(ms, 0, 65535 * 20) % 20 == 0, f"時段要對齊 20 ms：{ms}")
    return ms // 20


def rgb(color):
    require(isinstance(color, str) and re.fullmatch('#[0-9a-fA-F]{6}', color), f"色碼錯誤 {color}")
    return bytes.fromhex(color[1:])


def branch(params, slave, participants):
    masks, starts, lengths = (params[k] for k in ('slaveMasks', 'virtualStarts', 'virtualLengths'))
    require(0 < len(masks) == len(starts) == len(lengths) <= 64, "跨板路徑陣列長度唔一致")
    selected = []
    active = total = 0
    for mask, start, length in zip(masks, starts, lengths):
        active |= integer(mask, 1, (1 << 20) - 1)
        end = integer(start) + integer(length, 1)
        total = max(total, integer(end, 1))
        if mask & (1 << (slave - 1)):
            selected.append((start, length))
    require(active == sum(1 << (s - 1) for s in participants), "mask 同參與板唔一致")
    require(len(selected) == 1, f"Slave {slave} 必須屬於一條支線")
    return (*selected[0], total)


def per_channel(key, p, sid, end, duration):
    """單色／正弦用現成標量波形，分組轉場保留毫秒延遲。"""
    if key in ('RGB On (current color)', 'RGB Off', 'RGB Smooth Sine Breath'):
        sine = key == 'RGB Smooth Sine Breath'
        allowed = {'color', 'brightnessMin', 'brightnessMax', 'cycleDurationMs'} if sine else (
            set() if key == 'RGB Off' else {'color', 'brightness'})
        require(set(p) <= allowed, f'{key} 有未支援參數')
        color = rgb('#000000' if key == 'RGB Off' else p['color'])
        high = integer(p['brightnessMax'] if sine else p.get('brightness', 255), 0, 255)
        low = integer(p['brightnessMin'], 0, high) if sine else 0
        f = 0
        if sine:
            cycle = integer(p['cycleDurationMs'], 1)
            f, remainder = divmod(duration * 200, cycle)
            require(not remainder and 0 < f <= 65535, '正弦時長需為週期的 0.1 倍整數')
        return [dict(type='math_now' if sine else 'keep', end_Time=end, phi=3072, F=f,
                     l_lim=round(value * 16 * low / 255), l_max=round(value * 16 * high / 255))
                for value in color]

    options = {
        'cross.all_fade_between': {'fromColor', 'toColor'},
        'cross.all_fade_in': {'color', 'holdDurationMs'},
        'cross.seq_on': {'color', 'stepIntervalMs'},
        'cross.seq_fade_out': {'fromColor', 'stepIntervalMs'},
        'cross.seq_swipe_out': {'fromColor', 'stepIntervalMs', 'direction'},
    }
    require(key in options, f'未移植 {key}')
    require(set(p) <= options[key] | {'slaveMasks', 'fadeMs'}, f'{key} 有未支援參數')
    masks = [integer(m, 1, (1 << 20) - 1) for m in p['slaveMasks']]
    index = next((i for i, m in enumerate(masks) if m & (1 << (sid - 1))), None)
    require(index is not None, f'Slave {sid} 唔在 {key} 遮罩內')
    interval = integer(p['stepIntervalMs']) if key.startswith('cross.seq_') else 0
    delay = integer(index * interval)
    fade = integer(p['fadeMs'])
    if 'holdDurationMs' in p:
        require(fade + integer(p['holdDurationMs']) <= duration * 20, '片段未包含完整保持時間')
    start = rgb(p['fromColor'] if 'fromColor' in options[key] else '#000000')
    target = rgb(p['color'] if 'color' in options[key] else
                 p['toColor'] if 'toColor' in options[key] else '#000000')
    edge = 1 + integer(p['direction'], 0, 1) if key == 'cross.seq_swipe_out' else 0
    return [dict(type='cross_fade', delay_ms=delay, fade_ms=fade, edge=edge,
                 l_lim=a * 16, l_max=b * 16, end_Time=end) for a, b in zip(start, target)]


def compile_track(story, track, count, brightness):
    sid = track['slaveId']
    require(set(track) == {'slaveId', 'output', 'clips'}, "尚未支援額外 track 時序或圖層")
    require(set(track['output']) == {'kind', 'slot'} and track['output']['kind'] == 'rgb', '只支援 RGB')
    programs = [[], [], []]
    end = elapsed = 0
    for clip in track['clips']:
        require(set(clip) == {'atMs', 'durationMs', 'clock', 'onEnd', 'effect'} and
                clip['clock'] == 'show' and clip['onEnd'] == 'off', '未支援的時鐘或結束政策')
        require(integer(clip['atMs'], 0, 65535 * 20) == elapsed, '片段有空隙或重疊')
        elapsed += integer(clip['durationMs'], 1, 65535 * 20)
        # 第一次到達邊界嘅視覺幀先換段，避免逐段取整累積誤差。
        next_frame = (elapsed + 19) // 20
        duration = integer(next_frame - end, 1)
        end = next_frame
        ref = clip['effect']
        require(isinstance(ref, dict) and set(ref) <= {'ref', 'key', 'params'} and
                ('ref' in ref) != ('key' in ref), '效果需要 ref 或 key')
        effect = story['effects'][ref['ref']] if 'ref' in ref else ref
        require(isinstance(effect, dict) and set(effect) <= {'params', 'key'}, '效果包含未支援欄位')
        p = {**effect.get('params', {}), **ref.get('params', {})}
        if effect['key'] != 'cross.breath_swipe_v3':
            if effect['key'].startswith('cross.'):
                active = 0
                for mask in p['slaveMasks']:
                    require(not active & integer(mask, 1, (1 << 20) - 1), '分組重複')
                    active |= mask
                require(active == sum(1 << (s - 1) for s in story['participants']), '分組同參與板唔一致')
            segs = per_channel(effect['key'], p, sid, end, duration)
            for ch, seg in zip(programs, segs):
                ch.append(seg)
            continue
        fixed = dict(speed=255, totalDurationMs=0, swipePalette='noPalette',
                     enableSwipe=True, cometSize=1)
        require(all(type(p[k]) is type(v) and p[k] == v for k, v in fixed.items()),
                "只支援單點彗星、無色盤的掃光呼吸")
        require(set(p) == set(fixed) | {'direction', 'brightnessMin', 'brightnessMax', 'cycleDurationMs',
                'color', 'cometColor', 'slaveMasks', 'virtualStarts', 'virtualLengths'}, '效果參數唔完整')
        start, length, total = branch(p, sid, story['participants'])
        require(count <= length, f'Slave {sid} 實接 {count} 粒超出虛擬長度 {length}')
        cycle = frames(p['cycleDurationMs'])
        require(cycle > 0, '週期不可為零')
        low = integer(p['brightnessMin'], 0, 255)
        high = integer(p['brightnessMax'], low, 255)
        for ch, value, comet in zip(programs, rgb(p['color']), rgb(p['cometColor'])):
            ch.append(dict(type='cross_breath', path_start=start, path_length=length,
                           path_total=total, direction=integer(p['direction'], 0, 3),
                           cycle_frames=cycle, end_Time=end,
                           swipe=value * 16, comet=comet * 16,
                           l_lim=round(value * 16 * low / 255), l_max=round(value * 16 * high / 255)))
    require(elapsed == story['durationMs'] and end == frames(story['durationMs']) and end > 0, '演出長度同片段唔一致')
    for program in programs:
        for seg in program:
            for field in ('swipe', 'comet', 'l_lim', 'l_max'):
                if field in seg:
                    seg[field] = (seg[field] * brightness + 127) // 255
    return programs


def project(story, config, tracks):
    """WS2812 inventory 按設定列序連接；未指定輸出唔產生 entry。"""
    lanes = {}
    offset = 0
    for lane in config['rgb']:
        slot = lane['slot']
        require(re.fullmatch(r'RGB[1-9][0-9]*', slot) and slot not in lanes, f'無效或重複通道 {slot}')
        count = integer(lane['count'], 1, 32767)
        lanes[slot] = offset, count
        offset = integer(offset + count, 1, 32767)
    effects, groups, entries = [], [], []
    for i, track in enumerate(tracks, 1):
        slot = track['output']['slot']
        require(slot in lanes, f"Slave {track['slaveId']} 缺少或重複 {slot}，唔會自動改接線")
        start, count = lanes.pop(slot)
        programs = compile_track(story, track, count, integer(config['brightness'], 0, 255))
        group = slot.lower()
        groups.append(dict(id=i, name=group, sel=[dict(type='ws2812', sel=f'{start}:{start+count}')]))
        for channel, program in zip('rgb', programs):
            name = group + '_' + channel
            effects.append(dict(id=integer(len(effects)+1, 1, 255), name=name, pixel_n=count,
                                step=1, spacing=0, offset=0, speed=1, reverse=False, program=program))
            entries.append(dict(group='strip.' + group, effect=name, write=channel))
    key = story['storyKey']
    return {
        'effects/effects.json': dict(version=1, effects=effects),
        'map/strip.json': dict(version=1, id=1, name='strip', groups=groups),
        f'modes/{key}.json': dict(version=1, id=story['modeId'], name=key, mapping='strip',
                                  maxF=frames(story['durationMs']), play_loop=-1, map=entries),
        'registry.json': dict(version=1, auto_play=False, on_end='stop', list=[key]),
    }


def convert(story, configs, output):
    require(set(story) <= {'schemaVersion', 'project', 'storyKey', 'modeType', 'modeId', 'durationMs',
                           'effectManifestHash', 'sourceCatalog', 'participants', 'effects', 'tracks'},
            '尚未支援額外演出設定')
    require(story['schemaVersion'] == 2 and story['modeType'] == 'led', '只支援 LED schema 2')
    require(re.fullmatch('[a-zA-Z0-9_]{1,23}', story['storyKey']), '故事名稱錯誤')
    integer(story['modeId'], 1, 255)
    ids = [integer(i, 1, 20) for i in story['participants']]
    tracks = {}
    for track in story['tracks']:
        tracks.setdefault(integer(track['slaveId'], 1, 20), []).append(track)
    require(ids and len(ids) == len(set(ids)) and set(ids) == set(tracks), '每塊參與板都需要 track')
    require(not output.exists(), f'唔覆蓋已有目錄 {output}')
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        root = Path(tmp) / 'show'
        for sid in ids:
            config = json.loads((configs / f'slave{sid}.json').read_text(encoding='utf-8'))
            require(config['slave_id'] == sid and config['project'] == story['project'], '板號或專案不符')
            require(config['rgb_model'] == 'ws2812b', '只支援 WS2812B')
            pixel = root / f'slave{sid}' / 'pixel'
            for rel, doc in project(story, config, tracks[sid]).items():
                dest = pixel / rel
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
            _, errors = check_tree(pixel)
            require(not errors, '\n'.join(errors))
        root.rename(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('story', type=Path)
    parser.add_argument('configs', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    try:
        convert(json.loads(args.story.read_text(encoding='utf-8')), args.configs, args.output)
    except (OSError, ValueError, KeyError, TypeError, AttributeError, IndexError) as exc:
        parser.error(str(exc))
