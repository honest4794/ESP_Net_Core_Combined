"""核對跨板與獨立試播包內嘅 NCE、map、模式及演出幀。"""
import struct
import zlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile
from story_nce import picker, picker_assets, demo_assets
from story_cross import resolve, white_swipe

example = Path('example/nightingale')
cases = []
catalog = json.loads((example/'library/catalog.json').read_text())
modules = {e['segment'] for e in catalog if e.get('segment','').endswith('.nce')}
assert modules == {f.name for f in example.glob('*.nce')}
assert len([e for e in catalog if e['key'].startswith('cross.') and e['status']=='部分參數'])==15
with tempfile.TemporaryDirectory() as tmp:
    colours, cross, matrices, vu = [], [], [], []
    for kind, entries in [('highlight',30), ('colour',48), ('charge',20), ('plasma',20),('matrix',10), ('vu',23)]:
        dest = Path(tmp) / (kind+'.zip')
        module = kind+'_effects'
        subprocess.run([sys.executable,'tools/story_nce.py',kind,dest],check=True)
        subprocess.run([sys.executable,'tools/ncm.py','dump',example/(module+'.nce')],
                       stdout=subprocess.DEVNULL,check=True)
        with zipfile.ZipFile(dest) as archive:
            assert len(archive.namelist()) == entries and archive.testzip() is None
            for path in sorted(archive.namelist()):
                if '/modes/' not in path:
                    continue
                root = path.split('modes/')[0]
                role = 0 if kind in ("matrix","vu") else int(root[5])
                assert archive.read(root+'effects/'+module+'.nce') == (example/(module+'.nce')).read_bytes()
                mode = json.loads(archive.read(path))
                mapping = json.loads(archive.read(root+'map/strip.json'))
                values = mode['params'][module]
                n = values['pixel_n']//3
                payload = json.dumps(mapping)+'\n'+json.dumps(mode)+'\n'
                cmd = [Path(__file__).parent/'build/pxLayout_test','nce',module,str(n*3),str(len(values))]
                pixels = subprocess.check_output(cmd,text=True,input=payload)
                if len(values)==8 and role==1:
                    values['invalid']=1
                    bad = json.dumps(mapping)+'\n'+json.dumps(mode)+'\n'
                    assert subprocess.run(cmd,text=True,input=bad).returncode==2
                    del values['invalid']
                expected = list(range(n))
                if kind=='charge' and role==3:
                    expected = [*range(44),*range(89,93),*range(109,120)]
                if kind=='charge' and role==4:
                    expected = [*range(33),*range(150,183)]
                assert list(map(int,pixels.split()))==expected
                if kind=='vu':
                    vu.append(values)
                    continue
                if kind=='matrix':
                    matrices.append(values)
                    continue
                if kind=='colour':
                    colours.append(values)
                    continue
                assert values['role_id']==role
                if kind!='highlight':
                    cross.append(dict(module=module,frames=mode['maxF'],values=values))
                    continue
                profile = values['profile']
                story = json.loads((example/f'library/master/led/storyMode_0_v{profile}.json').read_text())
                assert mode['maxF']*20 == story['durationMs']
                clips = []
                swipe = None
                for t in sorted(story['tracks'], key=lambda t: t['layer']):
                    if t['slaveId'] != role:
                        continue
                    out = t['output']
                    if 'ref' in out:
                        out = story['outputs'][out['ref']]
                    if out['kind'] != 'rgb' or not any(m['slot']=='RGB1' for m in out.get('members',[out])):
                        continue
                    for c in resolve(story,t):
                        if c['effect']['key']=='cross.white_swipe_comet':
                            swipe = white_swipe(c['effect']['params'],role,range(2,7),n,133)[0]
                        clips.append(c)
                assert sum(c['effect']['key']=='cross.fixed_count_flash' for c in clips)==2
                cases.append(dict(mode=mode,clips=clips,swipe=swipe))
demo=demo_assets()
mapping=json.loads(demo['slave1/pixel/map/strip.json'])
mode=json.loads(demo['slave1/pixel/modes/standalone_demo.json'])
settings=mode['params']['catalog_effects']
assert [settings[k] for k in ('step','spacing','offset')]==[4,23,17] and mode['maxF']==1500
payload=json.dumps(mapping)+'\n'+json.dumps(mode)+'\n'
cmd=[Path(__file__).parent/'build/pxLayout_test','nce','catalog_effects','567','8']
assert list(map(int,subprocess.check_output(cmd,text=True,input=payload).split()))==list(range(189))
presets = []
assert sorted(picker())==list(range(1,238))
for effect_id, row in picker().items():
    assets = picker_assets(effect_id)
    root='pixel/'
    name, = json.loads(assets[root+'registry.json'])['list']
    mode = json.loads(assets[root+'modes/'+name+'.json'])
    module, = mode['params']
    value=mode['params'][module]
    payload = (json.dumps(json.loads(assets[root+'map/strip.json']))+'\n'+json.dumps(mode)+'\n').encode()
    cmd=[Path(__file__).parent/'build/pxLayout_test','nce',module,'192',str(len(value))]
    pixels=subprocess.check_output(cmd,input=payload)
    assert list(map(int,pixels.split()))==list(range(64))
    if row['family']=='native-matrix':
        assert module=='matrix_effects' and value['variant']==effect_id-190
    elif row['family']=='audio1d':
        assert module=='vu_effects' and value['pattern']==effect_id-40
    else:
        assert module=='catalog_effects' and value['pattern']==effect_id
        presets.append(value)
assert len(presets)==210
lookups = [(v['pattern'],zlib.crc32(field['key'].encode()),field['key'])
           for v in presets for field in next(r for r in catalog if r.get('id')==v['pattern'])['specific']]
assert len(lookups)==1826
subprocess.run(['node', Path(__file__).with_name('highlight.js')],
               input=json.dumps(dict(lookups=lookups,roles=cases,demo=settings,presets=presets,colours=colours,cross=cross,matrices=matrices,vu=vu)),text=True,check=True)

# 色盤關閉後應用指定的三色，對比 400 幀 WAMR 輸出的摘要。
custom=picker_assets(2,json.loads((example/'chase.json').read_text()))
packed=custom['pixel/effects/catalog_effects.nce']
assert zlib.crc32(packed[80:])==struct.unpack_from('<I',packed,20)[0]
mode=json.loads(custom['pixel/modes/fx_002.json'])['params']['catalog_effects']
digest=subprocess.check_output(['node','tools/story_profile.js',json.dumps(mode)],input=packed)
assert digest.strip()==b'2bf62ae720cae747df296d519cece3faf73ecfe19d0527ad04092225b32811e5'
for bad in ({}, {'usePalette':2}, {'color1':'#ff'}, {'gravity':1}, {'color2':-1}):
    try:
        picker_assets(2,bad)
    except ValueError:
        continue
    raise AssertionError(bad)
