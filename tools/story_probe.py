"""從夜鶯演出包抽出 S2、S3 RGB1 試燈，獨立測試基礎效果及接位。"""
import argparse
import json
from pathlib import Path

from story_cross import convert, integer, require, resolve


def phase_start(doc, track):
    phase = track.get('phase')
    if phase in (None, 'always'):
        return 0
    sid = track['slaveId']
    wait = next(p for p in doc['phases'] if p['id'] == 'wait')
    transition = next(t for t in wait['transitions'] if t['next'] == phase)
    return integer(transition['atMs'][sid - 1])


def probe(library):
    keys = ('develop', 'awakening_3', 'activation', 'core_pulse', 'storyMode_2', 'storyMode_0_v1')
    stories = {}
    ids = [2, 3]
    for key in keys:
        doc = json.loads((library / 'master/led' / (key + '.json')).read_text())
        require(doc['storyKey'] == key and doc['modeType'] == 'led', key)
        tracks = []
        for sid in ids:
            # 長著模式只抽流星底層，獨立增益層唔屬於呢個測試。
            track, = [t for t in doc['tracks'] if t['slaveId'] == sid and t['output'].get('slot') == 'RGB1'
                      and (key != 'storyMode_2' or t['layer'] == 1035)
                      and (key != 'storyMode_0_v1' or t['layer'] == 36)]
            when = track.get('when', {})
            require(not when or (key == 'storyMode_2' and set(when) == {'atMs', 'clock'} and
                    when['clock'] == 'show'), '條件軌道唔支援抽樣')
            start = phase_start(doc, track)
            clips = []
            for clip in resolve(doc, track):
                require(set(clip) <= {'atMs', 'clock', 'effect', 'durationMs', 'onEnd'} and
                        clip.get('onEnd') in ('off', 'continue'), '未知片段時序')
                at = start + clip.get('atMs', 0)
                if when and not clips:
                    require(at == 0 and clip['clock'] == 'clip', '流星時基不符')
                    at = integer(when['atMs'], 0, clip['durationMs'] - 1)
                    clip['durationMs'] -= at
                    clip['effect']['params']['seekMs'] = at
                if at and not clips:
                    clips.append(dict(atMs=0, durationMs=at, clock='show', onEnd='off',
                                      effect=dict(key='RGB Off')))
                clips.append(dict(atMs=at, durationMs=clip.get('durationMs', doc['durationMs'] - at),
                                  clock='show', onEnd='off', effect=clip['effect']))
            stop = clips[-1]['atMs'] + clips[-1]['durationMs']
            if stop < doc['durationMs']:
                require(track['clips'][-1].get('onEnd') == 'off', '欠缺結尾政策')
                clips.append(dict(atMs=stop, durationMs=doc['durationMs'] - stop, clock='show',
                                  onEnd='off', effect=dict(key='RGB Off')))
            tracks.append(dict(slaveId=sid, output=dict(kind='rgb', slot='RGB1'), clips=clips))
        stories[key] = dict(schemaVersion=2, project=doc['project'], storyKey=key, modeType='led',
                            participants=ids, durationMs=doc['durationMs'], tracks=tracks)
    return dict(schemaVersion=2, scope='rgb_probe', modeType='led', project=stories[keys[0]]['project'], storyKey='rgb1_probe',
                modeId=1, participants=ids, playlist=[dict(key=k) for k in keys],
                restDurationMs=0, stories=stories)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('library', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    convert(probe(args.library), args.library / 'config', args.output)
