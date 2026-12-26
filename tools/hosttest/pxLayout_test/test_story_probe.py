"""六幕連播，C loader、layout、四子幀、WebMaster 每格交叉核對。"""
import json
import subprocess
import tempfile
from pathlib import Path
from collections import Counter
from story_cross import convert, playlist, project, resolve
from story_library import locate, normal_sequence
from story_probe import probe

here = Path(__file__).parent
fixture = Path('example/nightingale/rgb1_probe')
show = json.loads((fixture / 'show.json').read_text())


def check_show(show, size):
    with tempfile.TemporaryDirectory() as temp:
        dest = Path(temp) / 'probe'
        convert(show, fixture, dest)
        for sid, n in [(2, 70), (3, 44)]:
            pixel = dest / f'slave{sid}/pixel'
            data = [json.loads((pixel / f).read_text()) for f in
                    ('effects/effects.json', 'map/strip.json', 'modes/rgb1_probe.json')]
            assert data[2]['maxF'] == size
            payload = ''.join(json.dumps(d)+'\n' for d in data)
            c = subprocess.check_output([here/'build/pxLayout_test', str(n), str(size+1)],
                                        text=True, input=payload).splitlines()
            js = subprocess.check_output(['node', here/'story_wave.js'], text=True,
                                         input=json.dumps(data[0])).splitlines()
            assert len(c) == len(js) == size+1 and c[0] == c[-1] and len(set(c)) > 500
            for frame, (a, b) in enumerate(zip(c, js)):
                assert a == b, (sid, frame, a, b)


# 兩個未用於夜鶯正片嘅效果，獨立測四方向、非整單元結尾同跨板接位。
common = dict(slaveMasks=[2, 4], virtualStarts=[44, 0], virtualLengths=[70, 44],
              speed=128, cycleDurationMs=3740, palette='noPalette')
veins = dict(key='cross.organic_energy_veins', params=dict(common, unitSize=40, cometCount=3,
             cometHeadLength=2, cometTrailLength=9, baseBrightness=0, surfaceBrightness=255,
             color='#40ff82'))
layered = dict(key='cross.organic_layered', params=dict(common, veinUnitSize=40, veinCometCount=3,
               veinCometHeadLength=1, veinCometTrailLength=5, veinSurfaceBrightness=255,
               pulseUnitSize=40, pulseCometHeadLength=1, pulseCometTrailLength=2, pulseWhiteHeatAmount=0,
               pulseBaseBrightness=26, pulseSurfaceBrightness=51, pulseSpeed=128, pulseCycleDurationMs=420,
               veinOpacity=220, pulseBase='#781400', pulseSurface='#ff3c00', veinSurface='#ffaa14'))
clips = [dict(atMs=i*4000, durationMs=4000, clock='show', onEnd='off',
              effect=dict(key=e['key'], params=dict(e['params'], direction=i//2)))
         for i,e in enumerate([veins, layered]*4)]
check_show(dict(schemaVersion=2, project=show['project'], storyKey='rgb1_probe', modeType='led',
                participants=[2, 3], modeId=1, durationMs=32000, tracks=[
                    dict(slaveId=s, output=dict(kind='rgb', slot='RGB1'), clips=clips) for s in (2, 3)]), 1600)
check_show(show, 17750)
show.pop('scope')
show['playlist'][0]['restAfter'] = True
show['restDurationMs'] = 30000
merged = playlist(show)
assert merged['durationMs'] == 385000
assert merged['tracks'][0]['clips'][2]['effect']['key'] == 'RGB Off'
show['playlist'][1]['durationMs'] = 0
try:
    playlist(show)
except ValueError:
    pass
else:
    raise AssertionError('測試模式唔可以當零長片段跳過')

# 兩粒同色共用值流，黑色 override 沿用訊號原色。
p = dict(ledPatternKeys=['solid_on', 'blink_twice', 'solid_on', 'long_turn_on', 'off'],
         overrideColors=['#ff0000', '#00ff00', '#ff0000', '#000000', '#000000'],
         **{'blink_twice.color': '#ffffff', 'long_turn_on.fadeInDuration': 250,
            'long_turn_on.color': '#0000ff'})
clip = dict(atMs=0, durationMs=4000, clock='show', onEnd='off',
            effect=dict(key='RGB SpecificColorPattern', params=p))
track = dict(slaveId=2, output=dict(kind='rgb', slot='RGB4'), clips=[clip])
s = dict(storyKey='signals', modeId=1, participants=[2], durationMs=4000)
config = dict(brightness=60, rgb=[dict(slot='RGB1', count=70), dict(slot='RGB4', count=5)])
doc = project(s, config, [track])
assert [sel['sel'] for sel in doc['map/strip.json']['groups'][0]['sel']] == ['70:71', '72:73']
programs = [e['program'] for e in doc['effects/effects.json']['effects']]
assert [(seg['end_Time'], seg['l_max']) for seg in programs[4][:4]] == [(5,960),(10,0),(15,960),(115,0)]
assert programs[8][0]['fade_ms'] == 250 and programs[8][0]['l_max'] == 960
assert all(prog[0]['l_max'] == 0 for prog in programs[9:])
p['ledPatternKeys'][0] = 'unknown'
try:
    project(s, config, [track])
except ValueError as exc:
    assert 'unknown' in str(exc)
else:
    raise AssertionError('未支援訊號唔可以靜默略過')


library = fixture.parent / 'library'
assert probe(library) == json.loads((fixture / 'show.json').read_text())
index = json.loads((library / 'index.json').read_text())
assert not index['deployable'] and len(index['modes']) == 31
catalog = json.loads((library / 'catalog.json').read_text())
keys = {entry['key'] for entry in catalog}
assert len(keys) == len(catalog) == index['catalogKeys']
for name, info in index['modes'].items():
    doc = json.loads((library / (name + '.json')).read_text())
    assert name.endswith('/' + doc['modeType'] + '/' + doc['storyKey'])
    assert info['tracks'] == len(doc['tracks'])
    assert Counter(c['effect']['key'] for t in doc['tracks'] for c in resolve(doc, t)) == info['effects']
    assert keys.issuperset(info['effects'])
assert sum(sum(d['effects'].values()) for d in index['modes'].values()) == index['clips'] == 6783
sequence = normal_sequence(json.loads((library / 'config/master.json').read_text()), index['modes'])
assert sequence == json.loads((library / 'normal.json').read_text())
for item in sequence['playlist']:
    start = item['atMs']
    assert locate(sequence, start) == dict(lap=0, key=item['key'], rest=False, elapsedMs=0)
    assert not locate(sequence, start + item['durationMs'] - 1)['rest']
    assert locate(sequence, start + item['durationMs'])['rest']
    assert locate(sequence, start + item['durationMs'] + item['restMs'] - 1)['rest']
assert sequence['durationMs'] == 985500 and locate(sequence, 985500)['lap'] == 1
assert locate(sequence, 985500)['key'] == 'signals'

from story_roles import develop_assets, export
import zipfile
with tempfile.TemporaryDirectory() as temp:
    dest=Path(temp)/'roles.zip'
    export(dest)
    with zipfile.ZipFile(dest) as archive:
        assert archive.testzip() is None
        shows=json.loads(archive.read('index.json'))['shows']
        assert shows.keys()==index['modes'].keys()
        for name, row in shows.items():
            source=index['modes'][name]
            assert row['tracks']==source['tracks'] and row['clips']==sum(source['effects'].values())
            keys=Counter()
            for sid in row['roles']:
                role=json.loads(archive.read(f'{name}/slave{sid}/timeline.json'))
                for track in role['tracks']:
                    assert 'ref' not in track['target']
                    keys.update(c['effect']['key'] for c in track['clips'])
            assert keys==source['effects']
        assert json.loads(archive.read('master/servo/storyMode_0_v3/slave4/timeline.json'))['unmapped']
assets=develop_assets()
for sid,n in enumerate([189,110,120,183,194,152],1):
    data=[json.loads(assets[f'slave{sid}/pixel/'+key+'.json']) for key in
           ['effects/effects','map/strip','modes/develop_rgb']]
    payload=''.join(json.dumps(d)+'\n' for d in data)
    hashes=subprocess.check_output([here/'build/pxLayout_test',str(n),'1601',str(len(data[0]['effects']))],
                                   input=payload,text=True).splitlines()
    assert len(hashes)==1601 and hashes[0]==hashes[-1]
    if sid==2:
        # 1890 ms 在兩幀之間，下一段由第 95 幀起。
        assert any([s['end_Time'] for s in e['program']][:4]==[50,90,95,101] for e in data[0]['effects'])
