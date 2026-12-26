"""經 NC4 USB 橋逐 CID 診斷或部署 story_cross 產物。預設唯讀。"""
import argparse
import hashlib
import json
import re
import struct
import sys
import zipfile
from contextlib import closing
from pathlib import Path

import files
import nc4
from link import SerialLink

sys.path.append(str(Path(__file__).resolve().parents[2] / 'tools'))
from show_upload import check_tree, file_list
from story_cross import require
from story_nce import contents, FRAMES, picker, export as export_nce


def export_story(body, folder):
    from story_cross import convert, integer

    story = body['story']
    configs = body['configs']
    require(isinstance(configs, list) and 1 <= len(configs) <= 20, '需要 1 至 20 份 Slave 設定')
    ids = [integer(c['slave_id'], 1, 20) for c in configs]
    require(sorted(ids) == sorted(story['participants']) and len(ids) == len(set(ids)), '設定同參與板不符')
    for sid, config in zip(ids, configs):
        (folder / f'slave{sid}.json').write_text(json.dumps(config))
    convert(story, folder, folder / 'show')
    return folder / 'show'


def bindings(pairs):
    targets = {}
    for pair in pairs:
        require(re.fullmatch(r'(?:[1-9]|1[0-9]|20)=[a-fA-F0-9]{4}', pair), '格式為板號=四位十六進位CID')
        sid, code = pair.split('=')
        cid = int(code, 16)
        require(0 < cid < 65535 and cid not in targets.values() and sid not in targets, '保留位址或重複對映')
        targets[sid] = cid
    return targets


def diagnose(link, cid):
    link.addr = cid
    cmd, pages = link.request_status(nc4.str_u16('sys,storage,mem,tasks,ncm'))
    require(cmd == 0x1102, 'STATUS_GET 拒絕')
    status = {}
    for page in pages:
        n, = struct.unpack_from('<H', page)
        require(2 + n <= len(page), 'STATUS 分頁唔完整')
        status.update(json.loads(page[2:2+n]))
    require(status['sys']['cid'] == cid, f'回覆 CID 同 {cid:04X} 唔一致')
    _, data = link.request(0x3103, b'', expect={0x3104}, timeout=3)
    kind, mode, elapsed, total, running = struct.unpack('<BBIIB', data)
    status['playback'] = dict(kind=kind, mode=mode, elapsed_ms=elapsed, total_ms=total, running=running)
    return status


def nce_bundle(root, targets):
    # 只接受與本庫已驗證模組及接線逐位元一致的完整試播包，不執行外來 payload。
    try:
        with zipfile.ZipFile(root) as archive:
            names = archive.namelist()
            for kind in (*FRAMES, 'standalone_demo', 'develop_rgb'):
                expected = contents(kind)
                if sorted(names) != sorted(expected):
                    continue
                result = {}
                for path, data in expected.items():
                    sid, rel = path[5:].split('/',1)
                    require(sid in targets, '參與板同對映不符')
                    require(archive.getinfo(path).file_size == len(data) and archive.read(path)==data,
                            f'{path} 與本庫試播包不符')
                    result.setdefault(targets[sid],{})['/'+rel] = data
                require(len(result)==len(targets), '參與板同對映不符')
                return result
    except zipfile.BadZipFile as exc:
        raise ValueError('損壞的 NCE 試播包') from exc
    raise ValueError('未知的 NCE 試播包')


def bundle(root, targets):
    if root.is_file() and root.suffix.lower()=='.zip':
        return nce_bundle(root,targets)
    require({p.name for p in root.glob('slave*')} == {'slave'+s for s in targets}, '參與板同對映不符')
    result = {}
    reference = None
    for sid, cid in targets.items():
        pixel = root / ('slave' + sid) / 'pixel'
        _, errors = check_tree(pixel)
        require(not errors, '\n'.join(errors))
        paths = file_list(pixel)
        require(len(paths) == 4 and paths[:2] == ['effects/effects.json', 'map/strip.json']
                and re.fullmatch(r'modes/[a-zA-Z0-9_]{1,23}\.json', paths[2])
                and paths[-1] == 'registry.json', '需要單一完整 story_cross 演出')
        data = {'/pixel/' + path: (pixel / path).read_bytes() for path in paths}
        mode = json.loads(data['/pixel/' + paths[2]])
        signature = (mode['id'], mode['name'], mode['maxF'], data['/pixel/registry.json'])
        require(reference is None or signature == reference, '模式、長度或播放清單不一致')
        reference = signature
        result[cid] = data
    return result


def deploy(link, plan, backup):
    # 所有板完成預檢同備份先開始寫。逐檔確認，registry 排最後。
    backup.mkdir(mode=0o700)
    changes = []
    for cid, data in plan.items():
        state = diagnose(link, cid)
        if any(path.endswith('.nce') for path in data):
            ncm = state.get('ncm',{})
            require(ncm.get('show_frame')==1 and ncm.get('backend')=='wamr',
                    f'{cid:04X} 未確認 NCE 演出時基')
        st = state['storage']
        require(st['mode'] == 'app' and not st['pending'] and not state['playback']['running'],
                f'{cid:04X} 未停播、FAT 未接管或有待確認檔案')
        require(st['free'] >= sum(len(b) + 4096 for b in data.values()), '空間不足')
        for path, new in data.items():
            q = files.query(link, path)
            require(q['path'] == path and not q['pending'], '檔案狀態異常')
            old = None
            if q['exists']:
                old = files.download(link, path, chunk_size=512)
                require(hashlib.sha256(old).digest() == q['sha256'], '備份摘要不符')
                dest = backup / f'{cid:04X}' / path[1:]
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(old)
            if old != new:
                changes.append((cid, path, old, new))
    changes.sort(key=lambda row: row[1] == '/pixel/registry.json')
    (backup / 'changes.json').write_text(json.dumps([
        dict(cid=f'{cid:04X}', path=path, existed=old is not None, sha256=hashlib.sha256(new).hexdigest())
        for cid, path, old, new in changes], indent=2))
    touched = []
    try:
        for cid, path, old, new in changes:
            link.addr = cid
            q = files.query(link, path)
            require(q['exists'] == (old is not None) and not q['pending'] and
                    (old is None or hashlib.sha256(old).digest() == q['sha256']), '備份後檔案已改')
            touched.append((cid, path, old, new))
            files.upload(link, path, new, chunk_size=512)
            require(files.download(link, path, chunk_size=512) == new, '寫入後讀回不一致')
    except (Exception, KeyboardInterrupt):
        for cid, path, old, new in reversed(touched):
            try:
                link.addr = cid
                q = files.query(link, path)
                if q['exists'] and q['sha256'] == hashlib.sha256(new).digest():
                    if old is None:
                        files.delete(link, path)
                    else:
                        files.undo(link, path)
                q = files.query(link, path)
                require(not q['pending'] and (not q['exists'] if old is None else
                        q['exists'] and files.download(link, path, chunk_size=512) == old), '回復未確認')
            except Exception as exc:
                print(f'需核對備份 {backup} {cid:04X} {path} {exc}', file=sys.stderr)
        raise
    for cid, path, _, _ in changes:
        link.addr = cid
        if files.query(link, path)['pending']:
            files.confirm(link, path)
    print(f'已讀回核對 {len(changes)} 個改動。仍需重啟及核對模式。')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('port')
    parser.add_argument('targets', nargs='+', metavar='SID=CID')
    parser.add_argument('--show', type=Path)
    parser.add_argument('--apply-backup', type=Path, help='寫入，先備份至新目錄')
    args = parser.parse_args()
    try:
        targets = bindings(args.targets)
        require(not args.apply_backup or args.show, '寫入需要 --show')
        plan = bundle(args.show, targets) if args.show else {}
        with closing(SerialLink(args.port)) as link:
            failed = False
            for sid, cid in targets.items():
                try:
                    state = diagnose(link, cid)
                    if plan:
                        state['different'] = [path for path, data in plan[cid].items()
                            if files.query(link, path)['sha256'] != hashlib.sha256(data).digest()]
                    print(json.dumps(dict(slave=sid, cid=f'{cid:04X}', status=state), ensure_ascii=False))
                except (RuntimeError, ValueError, KeyError, struct.error) as exc:
                    print(f'Slave {sid} CID {cid:04X} 未確認 {exc}', file=sys.stderr)
                    failed = True
            require(not failed, '未能確認全部裝置')
            if args.apply_backup:
                deploy(link, plan, args.apply_backup)
    except (OSError, RuntimeError, KeyError, ValueError, struct.error) as exc:
        parser.error(str(exc))
