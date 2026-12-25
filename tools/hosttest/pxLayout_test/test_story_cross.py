"""用兩塊板嘅 RGB1 長度，驗證 JSON → C parser → 子幀。"""
import json
import subprocess
import tempfile
from pathlib import Path

from story_cross import convert


def render(root, sid, n):
    pixel = root / f'slave{sid}/pixel'
    payload = ''.join(json.dumps(json.loads((pixel / name).read_text())) + '\n' for name in
                      ('effects/effects.json', 'map/strip.json', 'modes/usb_breath_tricolor.json'))
    program = Path(__file__).parent / 'build/pxLayout_test'
    result = subprocess.run([program, str(n)], text=True, input=payload, stdout=subprocess.PIPE, check=True)
    return {row[0]: row[1:] for row in (list(map(int, line.split())) for line in result.stdout.splitlines())}


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    story = json.loads(Path('example/nightingale/usb_breath_tricolor.json').read_text())
    for sid, count in enumerate((189, 70), 1):
        config = dict(slave_id=sid, project=story['project'], rgb_model='ws2812b', brightness=60,
                      rgb=[dict(slot='RGB1', count=count)])
        (root / f'slave{sid}.json').write_text(json.dumps(config))
    convert(story, root, root / 'show')
    a, b = render(root / 'show', 1, 189), render(root / 'show', 2, 70)
    assert a[0] == [56, 960, 94] and b[218] == [0, 0, 0] and b[219] == a[0]
    assert a[300] == [960]*3 and b[300] == [0]*3
    assert a[1200] != a[0] and a[2100] != a[1200]
    story['effects']['breath_green'] = dict(key='cross.seq_fade_out',
        params=dict(slaveMasks=[1, 2], stepIntervalMs=4360, fadeMs=40, fromColor='#ff0000'))
    convert(story, root, root / 'fade')
    b = render(root / 'fade', 2, 70)
    assert b[218] == [960, 0, 0] and b[219] == [480, 0, 0] and b[300] == [0]*3
    from copy import deepcopy
    samples = [
        ('RGB Off', {}, [0, 0, 0]),
        ('RGB On (current color)', dict(color='#00ff00'), [0, 960, 0]),
        ('RGB Smooth Sine Breath', dict(color='#ffffff', brightnessMin=0, brightnessMax=255,
                                       cycleDurationMs=6000), [0, 0, 0]),
        ('cross.all_fade_in', dict(color='#ff0000', holdDurationMs=100), [0, 0, 0]),
        ('cross.all_fade_between', dict(fromColor='#0000ff', toColor='#ffa000'), [0, 0, 960]),
        ('cross.seq_on', dict(color='#ff0000', stepIntervalMs=10), [0, 0, 0]),
        ('cross.seq_swipe_out', dict(fromColor='#ff0000', stepIntervalMs=10, direction=1), [960, 0, 0]),
    ]
    for index, (key, params, first) in enumerate(samples):
        if key.startswith('cross.'):
            params.update(slaveMasks=[1, 2], fadeMs=1000)
        sample = deepcopy(story)
        sample['effects']['breath_green'] = dict(key=key, params=params)
        dest = root / str(index)
        convert(sample, root, dest)
        assert render(dest, 2, 70)[0] == first, key

    multi = deepcopy(story)
    extra = deepcopy(multi['tracks'][1])
    extra['output']['slot'] = 'RGB2'
    extra['clips'][0]['durationMs'] -= 1
    extra['clips'][1]['atMs'] -= 1
    extra['clips'][1]['durationMs'] += 1
    multi['tracks'].append(extra)
    config['rgb'].append(dict(slot='RGB2', count=22))
    (root / 'slave2.json').write_text(json.dumps(config))
    convert(multi, root, root / 'multi')
    mp = json.loads((root / 'multi/slave2/pixel/map/strip.json').read_text())
    assert mp['groups'][1]['sel'][0]['sel'] == '70:92'
    assert json.loads((root / 'multi/slave2/pixel/registry.json').read_text())['on_end'] == 'stop'
    story['tracks'][1]['output']['slot'] = 'RGB8'
    try:
        convert(story, root, root / 'bad')
        raise AssertionError('錯誤接線應拒絕轉換')
    except ValueError as exc:
        assert 'RGB8' in str(exc) and not (root / 'bad').exists()

    from link import SimLink
    from sim import SimDevice
    from story_usb import bindings, bundle, deploy
    import struct

    class Bridge(SimLink):
        fail = False
        clock = 0

        def send(self, cmd, payload=b''):
            self.device = devices[self.addr]
            if cmd == 0x1101:
                state = dict(sys=dict(cid=self.addr), ncm=dict(show_frame=self.clock,backend='wamr'), storage=dict(mode='app', free=100000, pending=0))
                raw = json.dumps(state).encode()
                self._dispatch([('frame', (0x1102, struct.pack('<H', len(raw)) + raw))])
            elif cmd == 0x3103:
                self._dispatch([('frame', (0x3104, bytes(11)))])
            elif self.fail and self.addr == 0x22 and cmd == 0x2001:
                raise RuntimeError('模擬第二板中斷')
            else:
                super().send(cmd, payload)

    targets = bindings(['1=0011', '2=0022'])
    devices = {cid: SimDevice(root / str(cid)) for cid in targets.values()}
    link = Bridge(None)
    plan = bundle(root / 'show', targets)
    deploy(link, plan, root / 'backup')
    link.fail = True
    try:
        deploy(link, bundle(root / 'fade', targets), root / 'fault')
        raise AssertionError('應該收到第二板中斷')
    except RuntimeError as exc:
        assert '第二板中斷' in str(exc)
    for cid, data in plan.items():
        for path, content in data.items():
            assert (devices[cid].root / path[1:]).read_bytes() == content

    from story_nce import export
    import zipfile
    archive = root/'show.zip'
    export(archive,'plasma')
    targets = {str(i):i*17 for i in (1,3,4,5,6)}
    devices = {cid: SimDevice(root / ('nce'+str(cid))) for cid in targets.values()}
    plan = bundle(archive,targets)
    link.fail = False
    try:
        deploy(link,plan,root/'old')
        raise AssertionError('舊時基必須拒絕')
    except ValueError as exc:
        assert '時基' in str(exc)
    link.clock = 1
    deploy(link,plan,root/'nce')
    for cid,data in plan.items():
        for path,content in data.items():
            assert (devices[cid].root/path[1:]).read_bytes()==content
    with zipfile.ZipFile(archive) as src, zipfile.ZipFile(root/'bad.zip','w') as dest:
        for path in src.namelist():
            dest.writestr(path, b'bad' if path.endswith('.nce') else src.read(path))
    try:
        bundle(root/'bad.zip',targets)
        raise AssertionError('拒絕改過的 NCE')
    except ValueError as exc:
        assert '不符' in str(exc)
