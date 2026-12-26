"""夜鶯跨板試播。每包一個 NCE，輸出目錄同 CID 由使用者核對，唔自動上板。"""
import argparse
import json
import re
import struct
import subprocess
import zlib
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


def picker():
    rows = json.loads((HERE/'library/catalog.json').read_text())
    return {row['id']: row for row in rows if 'id' in row}


def picker_mode(effect_id):
    """用原 ID，目錄顯示次序與 ID 不同。每包一款，唔依賴之前模式留下嘅參數。"""
    row = picker()[effect_id]
    if row['family'] in ('audio1d', 'native-matrix'):
        kind = 'vu' if row['family']=='audio1d' else 'matrix'
        index = effect_id - (40 if kind=='vu' else 190)
        modes = [m for path,m in panel_assets(kind) if path.startswith('modes/')]
        return modes[index]
    module = 'catalog_effects'
    name = f'fx_{effect_id:03}'
    params = dict(pixel_n=192,speed=128,brightness=60,pattern=effect_id,
                  intensity=160,palette=0,direction=0,width=8 if row['family']=='wled2d' else 1)
    return dict(id=1,name=name,mapping='strip',maxF=1500,play_loop=-1,
                map=[dict(group='strip.panel',effect=module,write='rgb')],params={module:params})


def profile_nce(effect_id, values):
    """只改本庫固定模組的設定區，拒絕不屬於本效果的欄位。"""
    row = picker()[effect_id]
    if row['family'] in ('audio1d', 'native-matrix') or not isinstance(values, dict) or not 1 <= len(values) <= 32:
        raise ValueError('只接受 RGB 或 WLED 的 1 至 32 個專用參數')
    if effect_id==111 and 'stepDelayMs' in values and 'machineGunSpeed' in values:
        raise ValueError('同一速度只可指定一個名稱')
    fields = {v['key']: v for v in row['specific']}
    data = bytearray((HERE/'catalog_effects.nce').read_bytes())
    start, size, crc = struct.unpack_from('<III', data, 12)
    tag = b'NC_COLOR_CFG_V1\0' + bytes(264) + b'END!'
    if (data[:4]!=b'NCM1' or start!=80 or size!=len(data)-start or
            zlib.crc32(data[start:])!=crc or data.count(tag,start)!=1):
        raise ValueError('NCE 版本或設定區不符')
    pos = data.index(tag,start)+16
    struct.pack_into('<II',data,pos,effect_id,len(values))
    for key, value in sorted(values.items()):
        if key not in fields:
            raise ValueError(f'{effect_id} 沒有 {key}')
        field = fields[key]
        kind = field['kind']
        if kind=='Color' and isinstance(value,str) and re.fullmatch('#[0-9a-fA-F]{6}',value):
            value=int(value[1:],16)
        if kind=='Boolean' and type(value) is bool:
            value=int(value)
        if not (type(value) is int or kind=='Float' and type(value) is float) or not field['min']<=value<=field['max']:
            raise ValueError(f'{key} 類型或範圍不符')
        if effect_id==131 and key=='bpm' and value>255:
            raise ValueError('AmbulanceRedSingle 的 bpm 只支援 8-bit')
        pos+=8
        struct.pack_into('<If' if kind=='Float' else '<II',data,pos,
                         zlib.crc32(key.encode()),value if kind=='Float' else value & 0xffffffff)
    struct.pack_into('<I',data,20,zlib.crc32(data[start:]))
    mode = picker_mode(effect_id)['params']['catalog_effects']
    subprocess.run(['node',Path(__file__).with_name('story_profile.js'),json.dumps(mode)],
                   input=data,stdout=subprocess.PIPE,check=True,timeout=10)
    return bytes(data)


def picker_assets(effect_id, specific=None):
    mode = picker_mode(effect_id)
    module, = mode['params']
    name = mode['name']
    filename = module+'.nce'
    mapping = next(panel_assets('matrix'))[1]
    docs = {'map/strip':mapping, 'modes/'+name:mode,
            'registry':dict(auto_play=False,on_end='stop',list=[name])}
    payload = (HERE/filename).read_bytes() if specific is None else profile_nce(effect_id,specific)
    return {'pixel/effects/'+filename:payload, **{
        'pixel/'+p+'.json':(json.dumps(dict(version=1,**doc),indent=2)+'\n').encode()
        for p,doc in docs.items()}}


def demo_assets():
    """只處理 master/led/standalone_demo，S1 實接 RGB1，RGB2 為可選。"""
    from story_cross import require, resolve
    doc=json.loads((HERE/'library/master/led/standalone_demo.json').read_text())
    cfg=json.loads((HERE/'library/config/slave1.json').read_text())
    require(doc['storyKey']=='standalone_demo' and doc['durationMs']==30000
            and cfg['slave_id']==1 and cfg['project']==doc['project']
            and [(lane['slot'],lane['count']) for lane in cfg['rgb']]==[('RGB1',189)],
            'standalone_demo 時長或 S1 接線變動')
    by_key={row['key']:k for k,row in picker().items() if row['family']=='wled1d'}
    order={}
    for track in doc['tracks']:
        output=track['output']
        require(track['slaveId']==1 and output['kind']=='rgb', '示範演出改動')
        if output['slot']=='RGB2' and output.get('optional'):
            continue
        require(output['slot']=='RGB1', '示範演出只支援 RGB1')
        clip,=resolve(doc, track)
        when=track['when']
        (start,end),=when['windows']
        require(when['clock']=='document_elapsed' and when['periodMs']==30000 and when['onEnter']=='clear'
                and end==start+10000 and start not in order and clip['atMs']==0
                and clip['durationMs']==30000 and clip['onEnd']=='continue' and clip['clock']=='uptime'
                and clip['effect']['key'] in by_key and not clip['effect']['params'], '示範演出參數改動')
        order[start]=by_key[clip['effect']['key']]
    require(sorted(order)==[0,10000,20000], '三段時窗不完整')
    name=doc['storyKey']
    module='catalog_effects'
    gain=min(255,(cfg['brightness']*doc['composition']['rgbBrightnessPercent']+50)//100)
    params=dict(pixel_n=567,speed=128,brightness=gain,pattern=238,step=order[0],
                spacing=order[10000],offset=order[20000],intensity=128)
    docs={'map/strip':dict(id=1,name='strip',groups=[dict(id=1,name='rgb1',
               sel=[dict(type='ws2812',sel='0:189')])]),
          'modes/'+name:dict(id=doc['modeId'],name=name,mapping='strip',maxF=1500,play_loop=-1,
              map=[dict(group='strip.rgb1',effect=module,write='rgb')],params={module:params}),
          'registry':dict(auto_play=False,on_end='stop',list=[name])}
    root='slave1/pixel/'
    return {root+'effects/'+module+'.nce':(HERE/(module+'.nce')).read_bytes(),
            **{root+p+'.json':(json.dumps(dict(version=1,**data),indent=2)+'\n').encode()
               for p,data in docs.items()}}


def contents(kind):
    if kind=='develop_rgb':
        from story_roles import develop_assets
        return develop_assets()
    if kind=='standalone_demo':
        return demo_assets()
    if kind.startswith('fx_') and kind[3:].isdigit():
        return picker_assets(int(kind[3:]))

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


def export(output,kind,specific=None):
    if specific is not None and not kind.startswith('fx_'):
        raise ValueError('專用參數需要 fx_ID')
    entries = contents(kind) if specific is None else picker_assets(int(kind[3:]),specific)
    with zipfile.ZipFile(output,'x',zipfile.ZIP_DEFLATED) as archive:
        for path, data in entries.items():
            archive.writestr(path,data)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('kind',choices=[*FRAMES,"matrix","vu","standalone_demo","develop_rgb",*(f"fx_{k}" for k in picker())])
    ap.add_argument('output',type=Path)
    ap.add_argument('--specific',type=Path,help='效果專用參數 JSON')
    args = ap.parse_args()
    export(args.output,args.kind,json.loads(args.specific.read_text()) if args.specific else None)
