import hashlib
import sys
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

sys.path.insert(0, str(Path(__file__).resolve().parent))
from _ncm_sample import make_container  # noqa: E402

import nc4
from server import create_app


@pytest.fixture()
def client(workdir):
    app = create_app(sim_root=workdir / "fs")
    with TestClient(app) as c:
        r = c.post("/api/connect", json={"sim": True})
        assert r.status_code == 200, r.text
        yield c


def test_info(client):
    j = client.get("/api/info").json()
    assert j["connected"] is True
    assert j["sim"] is True


def test_status(client):
    r = client.get("/api/status?keys=sys,storage")
    assert r.status_code == 200, r.text
    data = r.json()["data"]
    assert data["sys"]["chip"] == "esp32-s3"
    assert data["storage"]["mode"] == "app"


def test_status_merges_device_pushed_pages(client):
    """真 firmware 會一 key 一頁（more=1）推 0x1102；WebMaster 要收齊先答。"""
    client.app.state.esp.link.device.status_paged = True
    r = client.get("/api/status?keys=sys,storage,log")
    assert r.status_code == 200, r.text
    j = r.json()
    data = j["data"]
    assert data["sys"]["chip"] == "esp32-s3"
    assert data["storage"]["mode"] == "app"
    assert "log" in data
    assert j["pages"] == 3
    r = client.post("/api/cmd", json={
        "cmd": "0x1101", "payload_hex": nc4.str_u16("sys,storage,log").hex(),
        "expect": ["0x1102"], "timeout": 3,
    })
    assert r.status_code == 200, r.text
    j = r.json()
    assert j["cmd"] == "0x1102"
    assert j["json"]["storage"]["mode"] == "app"
    assert j["pages"] == 3


def test_manifest_scan_and_upload_download(client):
    assert client.get("/api/manifest").status_code == 404
    assert client.post("/api/scan").status_code == 200
    m = client.get("/api/manifest").json()["data"]
    assert "/config/system.json" in m

    put = client.put("/api/file?path=/config/ui.json", content=b'{"x":1}')
    assert put.status_code == 200, put.text
    assert put.json()["size"] == 7
    assert put.json()["sha256"] == hashlib.sha256(b'{"x":1}').hexdigest()

    got = client.get("/api/file?path=/config/ui.json")
    assert got.status_code == 200
    assert got.content == b'{"x":1}'

    empty = client.put("/api/file?path=/config/empty.bin", content=b"")
    assert empty.status_code == 200, empty.text
    assert empty.json()["size"] == 0
    assert client.get("/api/file?path=/config/empty.bin").content == b""


def test_confirm_undo_delete(client):
    client.put("/api/file?path=/config/a.txt", content=b"old")
    r = client.put("/api/file?path=/config/a.txt", content=b"new").json()
    assert r["pending"] is False          # server 自動 confirm
    assert r["auto_confirmed"] is True
    assert client.get("/api/file?path=/config/a.txt").content == b"new"

    # confirm / delete 仍然可用（例如 legacy pending）
    j = client.post("/api/file/confirm", json={"path": "/config/a.txt"}).json()
    assert j["data"]["pending"] is False

    j = client.post("/api/file/delete", json={"path": "/config/a.txt"}).json()
    assert j["data"]["exists"] is False


def test_upload_auto_confirm_removes_bak(client, workdir):
    client.put("/api/file?path=/config/b.txt", content=b"v1")
    r = client.put("/api/file?path=/config/b.txt", content=b"v2").json()
    assert r["auto_confirmed"] is True
    assert r["pending"] is False
    assert not (workdir / "fs" / "config" / "b.txt.bak").exists()
    assert client.get("/api/file?path=/config/b.txt").content == b"v2"
    assert client.get("/api/file?path=/config/a.txt").status_code == 404


def test_firmware_ota(client, workdir):
    data = bytes(range(256)) * 20
    r = client.post("/api/firmware?apply=1", content=data)
    assert r.status_code == 200, r.text
    assert r.json()["data"]["size"] == len(data)
    assert (workdir / "fs" / "firmware.bin").read_bytes() == data


def test_firmware_chip_guard(client):
    data = bytes(range(256)) * 10
    r = client.post("/api/firmware?expect_chip=esp32p4", content=data)
    assert r.status_code == 409, r.text
    det = r.json()["detail"]
    assert det["kind"] == "chip_mismatch"
    assert det["board"] == "esp32-s3"

    r = client.post("/api/firmware?expect_chip=esp32s3", content=data)
    assert r.status_code == 200, r.text


def test_cmd(client):
    payload = nc4.str_u16("sys")
    r = client.post("/api/cmd", json={
        "cmd": "0x1101", "payload_hex": payload.hex(),
        "expect": ["0x1102"], "timeout": 3,
    })
    assert r.status_code == 200, r.text
    j = r.json()
    assert j["cmd"] == "0x1102"
    assert j["json"]["sys"]["chip"] == "esp32-s3"


def test_ws_log_streams_lines(client):
    state = client.app.state.esp
    with client.websocket_connect("/ws/log") as ws:
        hello = ws.receive_json()
        assert hello["type"] == "hello"
        assert hello["connected"] is True
        # 連上後可能先收到 backlog（sim 連線時已有 log）；吃掉它再測即時流。
        msg = ws.receive_json()
        if msg["type"] == "backlog":
            msg = None
        state.broadcast({"type": "line", "text": "I (1) sim: hello", "ts": 1.0})
        ev = ws.receive_json()
        assert ev["type"] == "line"
        assert "hello" in ev["text"]


def test_shared_log_tail_and_activity(client):
    # 先讓 sim 產生一些 device log
    client.get("/api/status?keys=sys")
    tail = client.get("/api/log/tail?n=50").json()["events"]
    assert isinstance(tail, list) and tail
    last_seq = tail[-1]["seq"]
    more = client.get(f"/api/log/tail?n=50&since={last_seq}").json()["events"]
    assert all(e["seq"] > last_seq for e in more)

    r = client.post("/api/reboot", headers={"X-Actor": "ai"})
    assert r.status_code == 200
    acts = client.get("/api/activity?n=20").json()["events"]
    assert any(e.get("actor") == "ai" and "reboot" in e.get("action", "")
               for e in acts)

    client.post("/api/log/note", json={"actor": "ai", "text": "hello from agent"})
    acts = client.get("/api/activity?n=20").json()["events"]
    assert any(e.get("type") == "activity" and e.get("text") == "hello from agent"
               for e in acts)

    # AI 的讀取也要出現在活動（X-Actor: ai）
    client.get("/api/status?keys=sys", headers={"X-Actor": "ai"})
    acts = client.get("/api/activity?n=20").json()["events"]
    assert any(e.get("actor") == "ai" and e.get("action") == "GET /api/status"
               for e in acts)


def test_not_connected_returns_409(workdir):
    app = create_app(sim_root=workdir / "fs2")
    with TestClient(app) as c:
        r = c.get("/api/status")
        assert r.status_code == 409


def test_drive_list_read_write_delete(workdir):
    root = workdir / "drive"
    (root / "config").mkdir(parents=True)
    (root / "config" / "a.json").write_text('{"a":1}', encoding="utf-8")
    app = create_app(sim_root=workdir / "fs3")
    with TestClient(app) as c:
        j = c.get("/api/drive/list", params={"root": str(root), "path": "/config"}).json()
        assert [e["n"] for e in j["data"]["entries"]] == ["a.json"]
        assert j["data"]["path"] == "/config"

        r = c.get("/api/drive/file", params={"root": str(root), "path": "/config/a.json"})
        assert r.content == b'{"a":1}'

        r = c.put("/api/drive/file",
                  params={"root": str(root), "path": "/config/sub/b.txt"},
                  content=b"hello")
        assert r.status_code == 200, r.text
        assert (root / "config" / "sub" / "b.txt").read_bytes() == b"hello"

        r = c.post("/api/drive/delete", json={"root": str(root), "path": "/config/sub"})
        assert r.status_code == 400          # 資料夾要 recursive
        r = c.post("/api/drive/delete",
                   json={"root": str(root), "path": "/config/sub", "recursive": 1})
        assert r.status_code == 200
        assert not (root / "config" / "sub").exists()


def test_drive_rejects_traversal(workdir):
    root = workdir / "drive2"
    root.mkdir()
    app = create_app(sim_root=workdir / "fs4")
    with TestClient(app) as c:
        r = c.get("/api/drive/list", params={"root": str(root), "path": "/../"})
        assert r.status_code == 400
        r = c.get("/api/drive/file", params={"root": str(root), "path": "/../../etc/passwd"})
        assert r.status_code == 400


def test_devices_and_select(client):
    j = client.get("/api/devices").json()
    assert j["active"] == "sim"
    assert [d["device"] for d in j["devices"]] == ["sim"]
    assert client.get("/api/log/tail?n=5&device=sim").status_code == 200
    assert client.get("/api/log/tail?n=5&device=nope").status_code == 404
    r = client.post("/api/select", json={"device": "nope"})
    assert r.status_code == 404

    d = client.post("/api/disconnect").json()
    assert d["ok"] is True
    assert d["active"] is None
    assert d["devices"] == []
    assert client.get("/api/info").json()["connected"] is False


def test_empty_file_and_file_changed_ws(client):
    client.put("/api/file?path=/config/empty2.bin", content=b"")
    assert client.get("/api/file?path=/config/empty2.bin").content == b""
    with client.websocket_connect("/ws/log") as ws:
        assert ws.receive_json()["type"] == "hello"
        msg = ws.receive_json()
        if msg["type"] == "backlog":
            msg = None
        client.put("/api/file?path=/config/changed.txt", content=b"x")
        for _ in range(20):
            ev = ws.receive_json()
            if ev.get("type") == "file_changed" and ev.get("path") == "/config/changed.txt":
                assert ev.get("device") == "sim"
                break
        else:
            assert False, "冇收到 file_changed"


def test_container_view(client):
    blob = make_container(cmds=(0x3101,), meta=True)
    put = client.put("/api/file?path=/tasks/demo.nct", content=blob)
    assert put.status_code == 200, put.text
    r = client.get("/api/container?path=/tasks/demo.nct")
    assert r.status_code == 200, r.text
    data = r.json()["data"]
    assert data["valid"] is True, data["errors"]
    assert data["manifest"]["kind_name"] == "task"
    assert data["manifest"]["cmds"] == [0x3101]
    assert data["meta"]["requires"][0]["name"] == "gpio"

    # 壞檔：仍然 200，但 valid=false 同有錯誤（UI 可以顯示原因）
    client.put("/api/file?path=/tasks/bad.nct", content=b"not a container")
    bad = client.get("/api/container?path=/tasks/bad.nct").json()["data"]
    assert bad["valid"] is False and bad["errors"]


def test_story_export(client):
    import io
    import json
    import zipfile

    sample = Path(__file__).resolve().parents[3] / 'example/nightingale/usb_breath_tricolor.json'
    story = json.loads(sample.read_text())
    configs = [dict(slave_id=sid, project=story['project'], rgb_model='ws2812b', brightness=60,
                    rgb=[dict(slot='RGB1', count=n)]) for sid, n in enumerate((189, 70), 1)]
    story['effects']['breath_green']['params']['color'] = '#ff0000'
    body = dict(story=story, configs=configs)
    res = client.post('/api/story/export', json=body)
    assert res.status_code == 200, res.text[:200]
    with zipfile.ZipFile(io.BytesIO(res.content)) as archive:
        assert len(archive.namelist()) == 8
        effects = json.loads(archive.read('slave2/pixel/effects/effects.json'))['effects']
        assert [e['program'][0]['swipe'] for e in effects] == [960, 0, 0]
    configs[1]['rgb'][0]['slot'] = 'RGB8'
    assert client.post('/api/story/export', json=body).status_code == 422


def test_nce_probes(client):
    import io
    import zipfile
    for kind, count in [('charge',20), ('highlight',30), ('colour',48), ('plasma',20), ('matrix',10), ('vu',23), ('standalone_demo',4), ('develop_rgb',24)]:
        res = client.get('/api/story/probe/'+kind)
        assert res.status_code == 200 and res.headers['content-type']=='application/zip'
        with zipfile.ZipFile(io.BytesIO(res.content)) as z:
            assert len(z.namelist()) == count and z.testzip() is None
    assert client.get('/api/story/probe/missing').status_code == 404


def test_picker(client):
    import io
    import zipfile
    rows = client.get('/api/story/picker').json()
    assert [r['id'] for r in rows] == list(range(1,238))
    for i,module in [(30,'catalog'),(40,'vu'),(191,'matrix'),(237,'catalog')]:
        with zipfile.ZipFile(io.BytesIO(client.get(f'/api/story/probe/fx_{i}').content)) as z:
            assert len(z.namelist())==4 and f'pixel/effects/{module}_effects.nce' in z.namelist()
    assert client.get('/api/story/probe/fx_238').status_code == 404


def test_role_export(client):
    import io
    import json
    import zipfile
    with zipfile.ZipFile(io.BytesIO(client.get('/api/story/roles').content)) as z:
        index=json.loads(z.read('index.json'))
        assert not index['deployable'] and len(index['shows'])==31
        assert sum(d['clips'] for d in index['shows'].values())==6783
        assert 'pixel_exports/develop_rgb/slave6/pixel/modes/develop_rgb.json' in z.namelist()
