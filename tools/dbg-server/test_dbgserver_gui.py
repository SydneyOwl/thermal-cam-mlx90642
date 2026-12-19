import json
from pathlib import Path
import socket
import ssl
from tempfile import TemporaryDirectory
from time import monotonic, sleep
import unittest
from unittest.mock import patch

import dbgserver_lib as dbgserver

try:
    import tkinter as tk
    import dbgserver_gui
except ModuleNotFoundError as exc:
    if exc.name not in ("tkinter", "_tkinter"):
        raise
    raise unittest.SkipTest("Tk support unavailable") from exc

@unittest.skipUnless(getattr(ssl, "HAS_PSK", False), "OpenSSL PSK support required")
class DebugServerGuiTest(unittest.TestCase):
    def wait_for(self, predicate):
        until = monotonic() + 4
        while monotonic() < until:
            self.root.update()
            if predicate():
                return
            sleep(0.01)
        self.fail("GUI event did not arrive")

    def test_listener_updates_widgets_exports_and_resets_on_reconnect(self):
        try:
            self.root = tk.Tk()
        except tk.TclError as exc:
            self.skipTest(f"Tk display unavailable: {exc}")
        self.addCleanup(self.root.destroy)
        self.root.withdraw()
        with patch.object(dbgserver_gui, "local_addresses", return_value=("192.0.2.1",)):
            app = dbgserver_gui.App(self.root)
        self.assertEqual(set(app.buttons), set(dbgserver.OPERATIONS))
        self.assertEqual(app.addr.get(), "192.0.2.1")
        self.root.update_idletasks()
        self.assertLess(self.root.winfo_reqwidth(), 880)

        def stop_worker():
            if app.server:
                app.server.stop()
            if app.worker:
                app.worker.join(3)

        self.addCleanup(stop_worker)
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as reserved:
            reserved.bind(("127.0.0.1", 0))
            endpoint = reserved.getsockname()
        key = b"012345"
        client = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        client.check_hostname = False
        client.verify_mode = ssl.CERT_NONE
        client.minimum_version = client.maximum_version = ssl.TLSVersion.TLSv1_2
        client.set_ciphers(dbgserver.CIPHER)
        client.set_psk_client_callback(lambda _: (dbgserver.IDENTITY, key))
        app.key.set(key.decode("ascii"))
        app.port.set(str(endpoint[1]))
        snapshot = app.buttons["snapshot"]
        sample = dict.fromkeys(dbgserver.LOG_FIELDS, 0)
        sample.update(type="log", capture_fps10=120, display_fps10=113, probe_errors=2)
        result = {"type": "result", "id": 1, "status": "done"}
        hello = b'{"type":"hello","protocol":1}\n'
        with TemporaryDirectory() as folder:
            output = Path(folder) / "test.jsonl"
            app.set_path(output)
            with patch.object(dbgserver, "listen_address", return_value=endpoint):
                app.toggle_listener()
            self.wait_for(lambda: app.badge.cget("text") == "等待仪器连接")
            with socket.create_connection(endpoint, timeout=2) as raw, client.wrap_socket(raw) as peer:
                peer.sendall(hello + json.dumps(sample).encode() + b"\n")
                self.wait_for(lambda: app.stats[0].get() == "12.0 / 11.3")
                self.assertEqual(app.stats[1].get(), "2")
                self.assertEqual(str(snapshot.cget("state")), "disabled")
                peer.sendall(b'{"type":"permission","lease":77}\n')
                self.wait_for(lambda: str(snapshot.cget("state")) == "normal")
                snapshot.invoke()
                with peer.makefile("rb") as commands:
                    self.assertEqual(commands.readline(64), b"run 1 77 snapshot\n")
                peer.sendall(json.dumps(result).encode() + b'\n{"type":"permission","lease":0}\n')
                self.wait_for(lambda: str(snapshot.cget("state")) == "disabled")
                self.assertIn("#1 · 采集诊断快照 · 已完成", app.log.get("1.0", "end"))
                peer.sendall(b'{"type":"permission","lease":78}\n')
                self.wait_for(lambda: str(snapshot.cget("state")) == "normal")
            self.wait_for(lambda: "等待重连" in app.badge.cget("text"))
            self.assertEqual(str(snapshot.cget("state")), "disabled")
            with socket.create_connection(endpoint, timeout=2) as raw, client.wrap_socket(raw) as peer:
                peer.sendall(hello)
                self.wait_for(lambda: app.badge.cget("text") == "已连接 · 只读")
                self.assertEqual(app.stats[1].get(), "—")
                self.assertEqual(str(snapshot.cget("state")), "disabled")
                app.toggle_listener()
                self.wait_for(lambda: app.worker is None)
            entries = [json.loads(line) for line in output.read_text(encoding="utf-8").splitlines()]
            self.assertEqual(entries, [sample, {"type": "permission", "lease": 77}, result,
                                       {"type": "permission", "lease": 0}, {"type": "permission", "lease": 78}])
            self.assertEqual(app.toggle.cget("text"), "开始监听")
