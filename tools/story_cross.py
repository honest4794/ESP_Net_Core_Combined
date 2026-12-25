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
        require(not active & integer(mask, 1, (1 << 20) - 1), '分組重複')
        active |= mask
        end = integer(start) + integer(length, 1)
        total = max(total, integer(end, 1))
        if mask & (1 << (slave - 1)):
            selected.append((start, length))
    require(active == sum(1 << (s - 1) for s in participants), "mask 同參與板唔一致")
    require(len(selected) == 1, f"Slave {slave} 必須屬於一條支線")
    return (*selected[0], total)


def resolve(doc, track):
    for clip in track['clips']:
        src = clip['effect']
        require(set(src) <= {'key', 'ref', 'params', 'version'} and
                ('ref' in src) != ('key' in src), '效果要指定 ref 或 key')
        base = doc['effects'][src['ref']] if 'ref' in src else src
        require(set(base) <= {'key', 'params', 'version'}, '未知效果欄位')
        integer(base.get('version', 1), 1, 1)
        integer(src.get('version', 1), 1, 1)
        yield {**clip, 'effect': {'key': base['key'],
               'params': {**base.get('params', {}), **src.get('params', {})}}}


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

    if key == 'signal.fade':
        require(set(p) == {'color', 'brightness', 'fade'}, '訊號漸亮欄位錯誤')
        return [dict(type='cross_fade', delay_ms=0, fade_ms=integer(p['fade']), edge=0, l_lim=0,
                     l_max=round(v * 16 * integer(p['brightness'], 0, 255) / 255), end_Time=end)
                for v in rgb(p['color'])]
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


def activation_comet(p, sid, participants, count, end):
    fields = {'direction', 'fadeInDurationMs', 'effectDurationMs', 'initialCycleDurationMs',
              'finalCycleDurationMs', 'backgroundBrightness', 'positiveSineWave', 'initialCometCount',
              'finalCometCount', 'cometCoreLength', 'cometTailLength', 'backgroundColor', 'cometColor'}
    if p.get('topology') == 'each_output':
        require(set(p) <= fields | {'topology'}, '單路彗星唔接受跨板參數')
        start, length, total = 0, count, count
    else:
        require(set(p) <= fields | {'slaveMasks', 'virtualStarts', 'virtualLengths', 'fillStartBlocks'},
                '彗星參數錯誤')
        if 'fillStartBlocks' in p:
            require(p['fillStartBlocks'] == [0] * len(p['slaveMasks']), '彗星唔接受填充偏移')
        start, length, total = branch(p, sid, participants)
        require(count <= length, '實接長度超出彗星支線')
    fade = integer(p['fadeInDurationMs'])
    first = integer(p['initialCometCount'], 1, 16)
    bg = integer(p['backgroundBrightness'], 0, 255)
    sine = p.get('positiveSineWave', False)
    require(type(sine) is bool, 'positiveSineWave 要布林值')
    return [dict(type='cross_comet', end_Time=end, path_start=start, path_length=length,
                 path_total=total, direction=integer(p['direction'], 0, 3), fade_ms=fade,
                 ramp_ms=integer(p['effectDurationMs'], fade + 1),
                 cycle_ms=integer(p['initialCycleDurationMs'], 1),
                 final_ms=integer(p['finalCycleDurationMs'], 1),
                 initial_count=first, final_count=integer(p['finalCometCount'], first, 16),
                 core=integer(p['cometCoreLength'], 1, 255), tail=integer(p['cometTailLength'], 0, 255),
                 half_sine=int(sine), l_lim=round(a * 16 * bg / 255), l_max=b * 16)
            for a, b in zip(rgb(p.get('backgroundColor', '#000000')), rgb(p['cometColor']))]


def core_pulse(p, sid, participants, count, end):
    require(set(p) <= {'speed', 'cycleDurationMs', 'forwardPulsePeriodMs', 'stepBackPixels',
            'brightnessMax', 'palette', 'unitSize', 'cometHeadLength', 'cometTrailLength',
            'baseBrightness', 'surfaceBrightness', 'whiteHeatAmount', 'whitePulseDepth',
            'paletteBaseColor', 'palettePulseColor', 'paletteHeatColor', 'slaveMasks',
            'virtualStarts', 'virtualLengths', 'direction'}, '未知核心脈衝參數')
    start, length, total = branch(p, sid, participants)
    require(count <= length, '脈衝支線太短')
    cycle = max(240, integer(p['cycleDurationMs'], 1) * 128 // max(1, integer(p['speed'], 0, 255)))
    heat = integer(p['whiteHeatAmount'], 0, 255)
    limit = integer(p['brightnessMax'], 0, 255) * 16
    base = integer(p['baseBrightness'], 0, 255)
    surface = integer(p['surfaceBrightness'], 0, 255)
    colors = [rgb(p[f'palette{part}Color']) for part in ('Base', 'Pulse', 'Heat')]
    return [dict(type='cross_pulse', end_Time=end, path_start=start, path_length=length,
                 path_total=total, direction=integer(p.get('direction', 0), 0, 3),
                 cycle_ms=integer(cycle, 1), beat_ms=integer(p['forwardPulsePeriodMs'], 1),
                 unit=integer(p['unitSize'], 1, 255), back=integer(p['stepBackPixels'], 0, 255),
                 core=integer(p['cometHeadLength'], 1, 255), tail=integer(p['cometTrailLength'], 0, 255),
                 depth=integer(p['whitePulseDepth'], 0, 255), l_lim=round(a * base * limit / 255**2),
                 l_max=round((b * surface * (255-heat) + c * heat * 255) * limit / 255**3))
            for a, b, c in zip(*colors)]


def trace_meteor(p, sid, participants, count, end):
    require(set(p) <= {'seekMs', 'meteorIntensity', 'meteorSpeed', 'meteorSize', 'syncWithShowClock',
            'direction', 'cycleDurationMs', 'palette', 'slaveMasks', 'virtualStarts',
            'virtualLengths', 'fillStartBlocks'} and p['palette'] == 'nightingale_ice_blue_trace'
            and p['syncWithShowClock'] is True, '只支援同步冰藍流星')
    require(p.get('fillStartBlocks', [0] * len(p['slaveMasks'])) == [0] * len(p['slaveMasks']),
            '流星唔接受填充偏移')
    integer(p['cycleDurationMs'], 1)
    start, length, total = branch(p, sid, participants)
    require(count <= length and total >= 2, '流星支線長度錯誤')
    return [dict(type='cross_meteor', end_Time=end, path_start=start, path_length=length,
                 path_total=total, direction=integer(p['direction'], 0, 1),
                 core=integer(p['meteorSize'], 1, 255), channel=i, l_lim=0, l_max=4080,
                 seek_ms=integer(p.get('seekMs', 0)),
                 meteor_speed=integer(p['meteorSpeed'], 112, 255),
                 intensity=integer(p['meteorIntensity'], 0, 255)) for i in range(3)]


def white_swipe(p, sid, participants, count, end):
    require(set(p) <= {'color', 'palette', 'speed', 'direction', 'cometLength', 'fadeAmount',
            'trialCount', 'duration1Ms', 'duration2Ms', 'duration3Ms', 'slaveMasks', 'virtualStarts',
            'virtualLengths'} and p['palette'] == 'whitePalette', '只支援純色掃光')
    start, length, total = branch(p, sid, participants)
    require(count == length and any(rgb(p['color'])), '掃光需要實長支線及非黑主色')
    speed = integer(p['speed'])
    trials = integer(p['trialCount'], 1, 3)
    durations = [0, 0, 0]
    for i in range(trials):
        ms = integer(p[f'duration{i+1}Ms']) or 1000
        durations[i] = integer(ms * 65535 // speed if speed else ms * 256, 1)
    return [dict(type='cross_swipe', end_Time=end, path_start=start, path_length=length,
                 path_total=total, direction=integer(p['direction'], 0, 1), l_lim=0, l_max=value * 16,
                 core=integer(p['cometLength'], 1, 255), decay=integer(p['fadeAmount'], 40, 255),
                 trial1=durations[0], trial2=durations[1], trial3=durations[2]) for value in rgb(p['color'])]


def organic_flow(p, sid, participants, count, end, layered):
    start, length, total = branch(p, sid, participants)
    require(count <= length, '脈絡支線太短')
    options = {'slaveMasks', 'virtualStarts', 'virtualLengths', 'direction', 'cycleDurationMs',
               'speed', 'color', 'palette', 'brightnessMax', 'brightnessMin'}
    require(p.get('palette', 'noPalette') == 'noPalette' and p.get('brightnessMin', 0) == 0,
            '脈絡只接受明確顏色及零下限')

    def cycle(duration, speed):
        ms = integer(duration, 0, 65535) or 4000
        return integer(max(240, ms * 128 // max(1, integer(speed, 0, 255))), 1)

    color = rgb(p.get('color', '#000000'))
    if layered:
        options |= {'pulseUnitSize', 'pulseCometHeadLength', 'pulseCometTrailLength', 'pulseBaseBrightness',
                    'pulseSurfaceBrightness', 'pulseWhiteHeatAmount', 'veinUnitSize', 'veinCometHeadLength',
                    'veinCometTrailLength', 'veinSurfaceBrightness', 'veinCometCount', 'pulseSpeed',
                    'veinOpacity', 'pulseCycleDurationMs', 'pulseBase', 'pulseSurface', 'veinSurface'}
        unit = integer(p['veinUnitSize'], 1, 255)
        require(p['pulseUnitSize'] == unit and p['pulseCometHeadLength'] == 1 and
                p['pulseCometTrailLength'] == 2 and p['pulseWhiteHeatAmount'] == 0,
                '雙層需要相同單元及 1 頭 2 尾無白熱底層')
        base = rgb(p['pulseBase'])
        pulse = color if any(color) else rgb(p['pulseSurface'])
        surface = color if any(color) else rgb(p['veinSurface'])
        beat = cycle(p['pulseCycleDurationMs'], p['pulseSpeed'])
        opacity = integer(p['veinOpacity'], 0, 255)
        prefix = 'vein'
    else:
        options |= {'unitSize', 'cometHeadLength', 'cometTrailLength', 'baseBrightness',
                    'surfaceBrightness', 'cometCount'}
        unit = integer(p['unitSize'], 1, 255)
        base = pulse = bytes(3)
        surface = color
        beat, opacity, prefix = 0, 255, ''
    require(set(p) <= options, '未知脈絡參數')

    def field(name, hi=255):
        key = prefix + name[0].upper() + name[1:] if prefix else name
        return integer(p[key], 1 if name != 'surfaceBrightness' else 0, hi)

    limit = integer(p.get('brightnessMax', 255), 0, 255) * 16
    base_level = integer(p['pulseBaseBrightness' if layered else 'baseBrightness'], 0, 255)
    pulse_level = integer(p.get('pulseSurfaceBrightness', 0), 0, 255)
    return [dict(type='cross_veins', end_Time=end, path_start=start, path_length=length, path_total=total,
                 direction=integer(p.get('direction', 0), 0, 3), unit=unit, initial_count=field('cometCount', 16),
                 core=field('cometHeadLength'), tail=field('cometTrailLength'), depth=opacity,
                 cycle_ms=cycle(p['cycleDurationMs'], p['speed']), beat_ms=beat,
                 swipe=round(b * pulse_level * limit / 255**2), l_lim=round(a * base_level * limit / 255**2),
                 l_max=round(c * field('surfaceBrightness') * limit / 255**2))
            for a, b, c in zip(base, pulse, surface)]


def compile_track(story, track, count, brightness, *, projection=False):
    sid = track['slaveId']
    require(set(track) == {'slaveId', 'output', 'clips'}, "尚未支援額外 track 時序或圖層")
    require(set(track['output']) == {'kind', 'slot'} and track['output']['kind'] == 'rgb', '只支援 RGB')
    programs = [[], [], []]
    end = elapsed = 0
    for clip in resolve(story, track):
        require(set(clip) == {'atMs', 'durationMs', 'clock', 'onEnd', 'effect'} and
                clip['clock'] == 'show' and clip['onEnd'] == 'off', '未支援的時鐘或結束政策')
        require(integer(clip['atMs'], 0, 65535 * 20) == elapsed, '片段有空隙或重疊')
        elapsed += integer(clip['durationMs'], 1, 65535 * 20)
        # 第一次到達邊界嘅視覺幀先換段，避免逐段取整累積誤差。
        next_frame = (elapsed + 19) // 20
        duration = integer(next_frame - end, 1)
        end = next_frame
        effect = clip['effect']
        p = effect['params']
        participants = story['participants']
        if projection and 'slaveMasks' in p:
            # 診斷只揀個別輸出，未接嘅支線仍佔虛擬路徑。
            participants = [i for i in range(1, 21) if any(m & (1 << (i-1)) for m in p['slaveMasks'])]
            require(sid in participants, '本板唔在來源支線')
        spatial = {'cross.activation_comet': activation_comet, 'cross.organic_core_pulse': core_pulse,
                   'cross.seq_on_v3': trace_meteor, 'cross.white_swipe_comet': white_swipe}
        if effect['key'] in ('cross.organic_energy_veins', 'cross.organic_layered'):
            segs = organic_flow(p, sid, participants, count, end, effect['key'] == 'cross.organic_layered')
            for ch, seg in zip(programs, segs):
                ch.append(seg)
            continue
        if effect['key'] in spatial:
            segs = spatial[effect['key']](p, sid, participants, count, end)
            for ch, seg in zip(programs, segs):
                ch.append(seg)
            continue
        if effect['key'] == 'cross.breath_swipe_v3' and p.get('enableSwipe') is False:
            _, length, _ = branch(p, sid, participants)
            require(count <= length and set(p) <= {'brightnessMin', 'brightnessMax', 'cycleDurationMs',
                    'totalDurationMs', 'direction', 'enableSwipe', 'color', 'slaveMasks', 'virtualStarts',
                    'virtualLengths', 'fillStartBlocks'} and p.get('totalDurationMs', 0) == 0 and
                    p.get('fillStartBlocks', [0] * len(p['slaveMasks'])) == [0] * len(p['slaveMasks']),
                    '純呼吸含有未支援嘅參數')
            integer(p.get('direction', 0), 0, 3)
            p = {k: p[k] for k in ('brightnessMin', 'brightnessMax', 'cycleDurationMs', 'color')}
            effect = {'key': 'RGB Smooth Sine Breath'}
        if effect['key'] != 'cross.breath_swipe_v3':
            if effect['key'].startswith('cross.'):
                active = 0
                for mask in p['slaveMasks']:
                    require(not active & integer(mask, 1, (1 << 20) - 1), '分組重複')
                    active |= mask
                require(active == sum(1 << (s - 1) for s in participants), '分組同參與板唔一致')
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
        start, length, total = branch(p, sid, participants)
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


def signal_tracks(story, track, count):
    """相同訊號嘅燈共用一段值流，逐粒色及左右閃爍獨立。"""
    clips = list(resolve(story, track))
    specific = 'RGB SpecificColorPattern'
    if not any(c['effect']['key'] == specific for c in clips):
        yield '', [(0, count)], count, track
        return
    require(count <= 4096, '逐粒訊號超出支援長度')
    varying = []
    allowed = {'ledPatternKeys', 'overrideColors', 'long_turn_on.fadeInDuration',
               'long_turn_on.maxBrightness', 'long_turn_on.color', 'blink_twice.blinkTimes',
               'blink_twice.blinkDuration', 'blink_twice.gapDuration', 'blink_twice.waitDuration',
               'blink_twice.color', 'blink_twice.maxBrightness'}
    for clip in clips:
        e = clip['effect']
        if e['key'] == specific:
            p = e['params']
            require(set(p) <= allowed and len(p['ledPatternKeys']) == len(p['overrideColors']) == count,
                    '逐粒訊號長度不符或包含未支援參數')
            varying.append(p)
        else:
            require(e['key'] in ('RGB On (current color)', 'RGB Off', 'RGB Smooth Sine Breath'),
                    '逐粒訊號唔可以拆開空間效果')
    groups = {}
    for i in range(count):
        key = tuple((p['ledPatternKeys'][i], p['overrideColors'][i]) for p in varying)
        groups.setdefault(key, []).append(i)
    for index, pixels in enumerate(groups.values()):
        out = []
        for clip in clips:
            e = clip['effect']
            if e['key'] != specific:
                out.append(clip)
                continue
            p = e['params']
            i = pixels[0]
            kind, override = p['ledPatternKeys'][i], p['overrideColors'][i]
            require(kind in ('off', 'solid_on', 'long_turn_on', 'blink_twice'), f'未支援訊號 {kind}')
            def param(name, default):
                return p.get(kind + '.' + name, default)
            base = param('color', '#ffa500' if kind == 'blink_twice' else '#ffffff')
            color = override if any(rgb(override)) else base
            high = integer(param('maxBrightness', 255), 0, 255)
            level = round(max(rgb(base)) * high / 255) if any(rgb(override)) else high
            light = dict(key='RGB On (current color)', params=dict(color=color, brightness=level))
            off = dict(key='RGB Off')
            if kind == 'long_turn_on':
                light = dict(key='signal.fade', params=dict(color=color, brightness=level,
                             fade=integer(param('fadeInDuration', 0))))
            if kind != 'blink_twice':
                out.append({**clip, 'effect': off if kind == 'off' else light})
                continue
            times = integer(param('blinkTimes', 2), 1, 127)
            on = integer(param('blinkDuration', 100), 1)
            gap = integer(param('gapDuration', on), 1)
            wait = integer(param('waitDuration', 2000), 1)
            start = integer(clip['atMs'], 0, 65535 * 20)
            stop = start + integer(clip['durationMs'], 1, 65535 * 20)
            phase = 0
            while start < stop:
                length = on if phase % 2 == 0 else wait if phase == 2 * times - 1 else gap
                length = min(length, stop - start)
                out.append({**clip, 'effect': light if phase % 2 == 0 else off,
                            'atMs': start, 'durationMs': length})
                phase = (phase + 1) % (2 * times)
                start += length
                require(len(out) <= 65535, '訊號超出段數上限')
        runs = []
        for pixel in pixels:
            if runs and runs[-1][1] == pixel:
                runs[-1][1] += 1
            else:
                runs.append([pixel, pixel+1])
        yield f'_{index}', runs, len(pixels), {**track, 'clips': out}


def project(story, config, tracks, *, projection=False):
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
    for track in tracks:
        slot = track['output']['slot']
        require(slot in lanes, f"Slave {track['slaveId']} 缺少或重複 {slot}，唔會自動改接線")
        start, count = lanes.pop(slot)
        for suffix, ranges, size, part in signal_tracks(story, track, count):
            programs = compile_track(story, part, size, integer(config['brightness'], 0, 255),
                                     projection=projection)
            group = slot.lower() + suffix
            selectors = []
            for a, b in ranges:
                selectors.append(dict(type='ws2812', sel=f'{start+a}:{start+b}'))
            groups.append(dict(id=len(groups)+1, name=group, sel=selectors))
            for channel, program in zip('rgb', programs):
                name = group + '_' + channel
                effects.append(dict(id=integer(len(effects)+1, 1, 255), name=name, pixel_n=size,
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


def playlist(show):
    """合成一條連續時間軸，演出邊界唔使經串口另發命令。"""
    require(set(show) == {'schemaVersion', 'project', 'modeType', 'modeId', 'storyKey', 'participants',
                          'playlist', 'restDurationMs', 'stories'}, '播放清單欄位錯誤')
    tracks = {}
    previous = None
    elapsed = 0
    rest = integer(show['restDurationMs'], 0, 65535 * 20)
    for entry in show['playlist']:
        require(set(entry) <= {'key', 'durationMs', 'restAfter'} and
                type(entry.get('restAfter', False)) is bool, '播放項目欄位錯誤')
        story = show['stories'][entry['key']]
        require(story['storyKey'] == entry['key'] and story['modeType'] == 'led' and
                story['project'] == show['project'] and story['schemaVersion'] == 2 and
                sorted(story['participants']) == sorted(show['participants']), '演出識別碼或參與板不符')
        require(set(story) <= {'schemaVersion', 'project', 'modeType', 'modeId', 'storyKey',
                'participants', 'effects', 'durationMs', 'tracks', 'sourceCatalog', 'effectManifestHash'},
                '請先處理來源演出合成及時序')
        duration = integer(story['durationMs'], 1, 65535 * 20)
        require(entry.get('durationMs', duration) == duration, '片長與來源不符')
        seen = set()
        for track in story['tracks']:
            require(set(track) == {'slaveId', 'output', 'clips'}, '播放清單只接受已展開嘅輸出')
            identity = (track['slaveId'], track['output']['slot'])
            require(identity not in seen, '重複輸出')
            seen.add(identity)
            dst = tracks.setdefault(identity, dict(slaveId=track['slaveId'], output=track['output'], clips=[]))
            require(dst['output'] == track['output'], '輸出不一致')
            at = 0
            for clip in resolve(story, track):
                require(integer(clip['atMs'], 0, 65535 * 20) == at, '片段有空隙或重疊')
                dst['clips'].append({**clip, 'atMs': elapsed + at})
                at += integer(clip['durationMs'], 1, 65535 * 20)
            require(at == duration, '軌道長度不符')
            if entry.get('restAfter') and rest:
                dst['clips'].append(dict(atMs=elapsed + duration, durationMs=rest, clock='show',
                                         onEnd='off', effect=dict(key='RGB Off')))
        require(seen and seen == set(tracks) and (previous is None or seen == previous), '每幕需要相同輸出')
        previous = seen
        elapsed += duration + (rest if entry.get('restAfter') else 0)
    require(elapsed, '空白播放清單')
    return {**{k: show[k] for k in ('schemaVersion', 'project', 'modeType', 'modeId', 'storyKey', 'participants')},
            'tracks': list(tracks.values()), 'durationMs': elapsed, 'effects': {}}


def convert(story, configs, output):
    projection = story.get('scope') == 'rgb_probe'
    if projection:
        require('playlist' in story, '試燈需要獨立清單')
        story = {k: v for k, v in story.items() if k != 'scope'}
    if 'playlist' in story:
        story = playlist(story)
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
            for rel, doc in project(story, config, tracks[sid], projection=projection).items():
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
