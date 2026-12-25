"""夜鶯跨板試播。每包一個 NCE，輸出目錄同 CID 由使用者核對，唔自動上板。"""
import argparse
import json
from pathlib import Path
import zipfile

HERE = Path(__file__).resolve().parents[1]/'example/nightingale'
FRAMES = {'highlight': [1800,1600], 'colour': [256]*5, 'charge': [1000], 'plasma': [3765]}
CHARGE = {2: {'RGB1':70}, 3: {'RGB1':44,'RGB7':4,'RGB9':11},
          4: {'RGB1':33,'RGB9':33}, 5: {'RGB1':120}, 6: {'RGB1':82}}


def assets(kind, role, count):
    config = json.loads((HERE / f'library/config/slave{role}.json').read_text())
    expected = CHARGE[role] if kind=='charge' else {'RGB1':count}
    segments, offset, sizes = [], 0, {}
    for lane in config['rgb']:
        slot, n = lane['slot'], lane['count']
        if slot in expected:
            segments.append(dict(type='ws2812', sel=f'{offset}:{offset+n}'))
            sizes[slot] = n
        offset += n
    if (config['slave_id']!=role or config['brightness']!=60 or sizes!=expected
            or list(sizes)!=list(expected) or len(segments)!=len(expected)):
        raise ValueError(f'S{role} 接線或亮度變動')
    group = 'charge' if kind=='charge' else 'rgb1'
    yield 'map/strip', dict(id=1,name='strip',groups=[dict(id=1,name=group,sel=segments)])
    names = []
    for version, frames in enumerate(FRAMES[kind],1):
        name = f'{kind}_v{version}'
        fields = dict(pixel_n=sum(sizes.values())*3, brightness=config['brightness'])
        if kind=='colour':
            fields.update(variant=version,speed=2,reverse=0,step=[0,2,0,1,7][version-1],
                          spacing=255,offset=0)
        else:
            fields.update(role_id=role)
            if kind=='highlight':
                fields.update(profile=version)
        names.append(name)
        module = kind+'_effects'
        yield 'modes/'+name, dict(id=version,name=name,mapping='strip',maxF=frames,
              play_loop=-1,map=[dict(group='strip.'+group,effect=module,write='rgb')],
              params={module:fields})
    yield 'registry', dict(auto_play=False,on_end='stop',list=names)


def panel_assets(kind):
    yield 'map/strip', dict(id=1,name='strip',groups=[dict(id=1,name='panel',
          sel=[dict(type='ws2812',sel='0:64')])])
    names = []
    module = kind+'_effects'
    options = ('off','rain','rings','honeycomb','diagonal','wave','scan')
    if kind=='vu':
        options = [f'vu_{i:02}' for i in range(20)]
    for i, name in enumerate(options):
        names.append(name)
        if kind=='vu':
            fields = dict(pixel_n=192,speed=128,pattern=i,level=4096,brightness=60,threshold=0,sensitivity=100)
        else:
            fields = dict(pixel_n=192,speed=1,reverse=0,step=3,variant=i,brightness=60,size=4,zigzag=0)
        yield 'modes/'+name, dict(id=i+1,name=name,mapping='strip',maxF=500 if kind=='vu' else 768,play_loop=-1,
            map=[dict(group='strip.panel',effect=module,write='rgb')],params={module:fields})
    yield 'registry', dict(auto_play=False,on_end='stop',list=names)


def contents(kind):
    filename = kind+'_effects.nce'
    payload = (HERE / filename).read_bytes()
    if kind in ('matrix','vu'):
        return {'pixel/effects/'+filename:payload, **{
            'pixel/'+stem+'.json':(json.dumps(dict(version=1,**doc),indent=2)+'\n').encode()
            for stem,doc in panel_assets(kind)}}
    entries = {}
    for role, count in enumerate((189,70,44,33,120,82),1):
        if (kind,role) in [('charge',1),('plasma',2)]:
            continue
        root = f'slave{role}/pixel/'
        entries[root+'effects/'+filename] = payload
        for stem, doc in assets(kind,role,count):
            entries[root+stem+'.json'] = (json.dumps(dict(version=1,**doc),indent=2)+'\n').encode()
    return entries


def export(output,kind):
    entries = contents(kind)
    with zipfile.ZipFile(output,'x',zipfile.ZIP_DEFLATED) as archive:
        for path, data in entries.items():
            archive.writestr(path,data)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('kind',choices=[*FRAMES,"matrix","vu"])
    ap.add_argument('output',type=Path)
    args = ap.parse_args()
    export(args.output,args.kind)
