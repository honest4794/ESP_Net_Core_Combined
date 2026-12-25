"""從可信任嘅 Nightingale checkout 用原專案 authoring 工具展開 StoryMode。"""
import argparse
import csv
import hashlib
import importlib.util
import json
import tempfile
import sys
from collections import Counter
from pathlib import Path

from story_cross import integer, require, resolve


def write(path, doc):
    path.parent.mkdir(exist_ok=True, parents=True)
    with path.open('x', encoding='utf8') as stream:
        json.dump(doc, stream, ensure_ascii=False, allow_nan=False, separators=(',', ':'))
        stream.write('\n')


# NIGHTINGALE_STORY_SEQUENCE=1，i2cController.cpp 的 nextLedSequenceMode。
NORMAL = ('signals', 'storyMode_0_v1', 'awakening_3', 'activation', 'core_pulse',
          'storing_energy', 'storyMode_0_v2', 'storyMode_2', 'trans_am', 'storyMode_3', 'idle')


def normal_sequence(master, modes):
    """只產生 LED 正常循環。test 由 Master 手動停止，唔加入自動排程。"""
    require(master['runPolicy']['runMode'] == 0, '只支援 Nightingale 正常循環')
    story = master['story']
    configured = {e['key']: e for e in story['led']}
    require(len(configured) == len(story['led']) and configured['test']['durationMs'] == 0,
            'LED 模式重複或 test 時長改動')
    expected = set(NORMAL) - {'core_pulse'} | {'develop', 'plasma', 'test'}
    require(set(configured) == expected, 'Nightingale 循環鍵已改動，請核對 Master')
    rest = integer(story['restDurationMs'], 0, 65535 * 20)
    cursor = 0
    entries = []
    for key in NORMAL:
        duration = integer(modes['master/led/' + key]['durationMs'], 1, 65535 * 20)
        gap = (rest if key in ('storyMode_0_v1', 'storing_energy') else 0) or 500
        entries.append(dict(key=key, atMs=cursor, durationMs=duration, restMs=gap))
        cursor += duration + gap
    return dict(modeType='led', loop=True, durationMs=cursor, playlist=entries)


def locate(sequence, elapsed):
    require(type(elapsed) is int and elapsed >= 0, '演出時間要非負整數')
    lap, ms = divmod(elapsed, sequence['durationMs'])
    for item in reversed(sequence['playlist']):
        local = ms - item['atMs']
        if local >= 0:
            rest = local >= item['durationMs']
            return dict(lap=lap, key=item['key'], rest=rest,
                        elapsedMs=local - item['durationMs'] if rest else local)
    raise ValueError('時間軸缺少起點')


def library(source, dest, catalog):
    # 只由 CLI 指定嘅可信來源載入，WebMaster 上載唔會執行 Python。
    spec = importlib.util.spec_from_file_location('story_authoring', source / 'tools/story_authoring.py')
    api = importlib.util.module_from_spec(spec)
    sys.path.insert(0, str(source / "tools"))
    try:
        spec.loader.exec_module(api)
    finally:
        sys.path.pop(0)
    stories = source / 'firmware/shared/src/storymode'
    config = source / 'config'
    project = json.loads((config / 'project.json').read_text())
    master = json.loads((config / 'master.json').read_text())
    with (Path(__file__).resolve().parents[1] / 'docs/00_pm/nightingale-effects.csv').open(encoding='utf-8-sig') as f:
        rows = list(csv.reader(f))[1:]
    presets = json.loads(catalog.read_text())
    indexed = {item['key']: item for item in presets}
    require(len(indexed) == len(presets) and set(indexed) == {r[1] for r in rows if r[0]},
            'ColorPicker 目錄與本庫識別碼唔一致')
    for code, key, family, group, segment, status in rows:
        indexed.setdefault(key, {'key': key}).update(source=code, group=group, segment=segment, status=status)
    write(dest / 'config/project.json', project)
    write(dest / 'config/master.json', master)
    for entry in project['slaves']:
        sid = integer(entry['slaveId'], 1, 20)
        file = f'slave{sid}.json'
        require(entry['file'] == file, '板號與檔名不符')
        board = json.loads((config / file).read_text())
        require(board['slave_id'] == sid and board['project'] == project['project'], file)
        # 只取輸出與電源設定，唔將通訊憑證放入演出包。
        write(dest / 'config' / file, {k: board[k] for k in (
            'project', 'slave_id', 'rgb_model', 'rgb', 'brightness', 'power_limit_ma',
            'pca', 'gpio', 'digital', 'motor', 'spotlight') if k in board})
    modes = {}
    counts = Counter()
    for folder, scope in [('', 'master'), ('motor', 'master'), ('standalone', 'standalone')]:
        for path in sorted((stories / folder).glob('storyMode_*.json')):
            doc, _ = api.load_story_source(source, path)
            key = doc['storyKey']
            kind = doc['modeType']
            require(key.isascii() and key.replace('_', '').isalnum() and kind in ('led', 'servo'), key)
            name = f'{scope}/{kind}/{key}'
            require(name not in modes, name)
            usage = Counter()
            for track in doc['tracks']:
                sid = integer(track['slaveId'], 1, 20)
                if 'ref' in track['output']:
                    require(track['output']['ref'] in doc['outputs'], f'{name} S{sid} 輸出不存在')
                for clip in resolve(doc, track):
                    usage[clip['effect']['key']] += 1
            counts.update(usage)
            modes[name] = dict(durationMs=doc['durationMs'], tracks=len(doc['tracks']),
                               source=str(path.relative_to(stories)), sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                               effects=dict(sorted(usage.items())))
            write(dest / (name+'.json'), doc)
    for path in sorted((stories / 'motor/cues').glob('*.json')):
        cues, _ = api._read_json(path)
        write(dest / 'cues' / path.name, cues)
    for kind in ('led', 'servo'):
        for entry in master['story'][kind]:
            mode = modes[f"master/{kind}/{entry['key']}"]
            require(mode['durationMs'] == entry['durationMs'], f"{entry['key']} 時長衝突")
    write(dest / 'normal.json', normal_sequence(master, modes))
    probes = {'RGB Audio Active VU':'vu', 'output.hash_fraction':'highlight', 'state.scalar_counter':'highlight',
              'RGB Gradient Dynamic Palette':'colour'}
    for key, uses in counts.items():
        entry = indexed.setdefault(key, dict(key=key, status='只匯入來源'))
        entry['clips'] = uses
        if key in probes:
            entry.update(segment=probes[key]+'_effects.nce', status='試播限定')
    write(dest / 'catalog.json', list(indexed.values()))
    write(dest / 'index.json', dict(deployable=False, modes=modes, clips=sum(counts.values()),
                                    storyKeys=len(counts), catalogKeys=len(indexed)))
    print(f'{len(modes)} 份演出，{sum(counts.values())} 段，{len(counts)} 個使用中效果鍵，目錄共 {len(indexed)} 項')


def export(source, output, catalog=None):
    require(not output.exists(), f'目錄已存在 {output}')
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        dest = Path(temp) / 'library'
        library(source, dest, catalog or source / 'touch_lcd_controller/.pio/mon_catalog/native_catalog.json')
        dest.rename(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='可信任來源，會執行 tools/story_authoring.py')
    parser.add_argument('output', type=Path)
    parser.add_argument('--catalog', type=Path)
    args = parser.parse_args()
    export(args.source.resolve(), args.output, args.catalog)
