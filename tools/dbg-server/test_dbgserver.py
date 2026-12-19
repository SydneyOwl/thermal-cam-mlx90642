import json
import io
from queue import Queue
import socket
import ssl
import threading
import unittest
from unittest.mock import patch

import dbgserver_lib as dbgserver

class DebugServerTest(unittest.TestCase):
    def check_event(self, event):
        return dbgserver.decode(json.dumps(event).encode() + b"\n")

    def test_pairing_code_preserves_leading_zero_and_accepts_old_keys(self):
        self.assertEqual(dbgserver.pairing_key(" 012345 "), b"012345")
        legacy = bytes(range(16))
        self.assertEqual(dbgserver.pairing_key(legacy.hex()[:16] + "\n" + legacy.hex()[16:]), legacy)
        for invalid in ("12345", "1234567", "12A456", "１２３４５６", "012 345"):
            with self.assertRaises(ValueError):
                dbgserver.pairing_key(invalid)

    def test_diagnostics_are_allowlisted(self):
        log = dict.fromkeys(dbgserver.LOG_FIELDS, 0)
        log["type"] = "log"
        self.assertEqual(self.check_event(log), log)
        for private in ({"ssid": "test"}, {"raw": "data"}, {"key": "sensitive text"}):
            with self.assertRaises(ValueError):
                self.check_event(log | private)
        with self.assertRaises(ValueError):
            self.check_event({"type": "raw", "data": "unknown"})
        with self.assertRaises(ValueError):
            self.check_event({"type": "hello", "protocol": True})

        with self.assertRaises(ValueError):
            dbgserver.decode(b" " * dbgserver.MAX_LINE + b"\n")

    def test_console_clears_pending_work_on_revoke_and_reconnect(self):
        commands = dbgserver.Commands()
        self.assertFalse(commands.submit("logs-normal"))
        commands.set_permission(120)
        self.assertFalse(commands.submit("raw-input"))
        for _ in range(4):
            self.assertTrue(commands.submit("logs-normal"))
        self.assertFalse(commands.submit("snapshot"))
        self.assertEqual(commands.take(), (120, "logs-normal"))
        commands.set_permission(0)
        commands.set_permission(121)
        self.assertIsNone(commands.take())
        self.assertTrue(commands.submit("snapshot"))
        self.assertEqual(commands.take(), (121, "snapshot"))

    def test_feedback_uses_fixed_types_and_statuses(self):
        event = {"type": "result", "id": 1, "status": "done"}
        self.assertEqual(self.check_event(event), event)
        for invalid in ({"raw": "data"}, {"status": "custom"}, {"id": True}, {"id": 0}):
            with self.assertRaises(ValueError):
                self.check_event(event | invalid)
        with self.assertRaises(ValueError):
            self.check_event({"type": "permission", "lease": "yes"})

    @unittest.skipUnless(getattr(ssl, "HAS_PSK", False), "OpenSSL PSK support required")
    def test_command_and_feedback_use_the_current_lease(self):
        key = bytes(range(16))
        ready = threading.Event()

        class TestCommands(dbgserver.Commands):
            def set_permission(self, lease):
                super().set_permission(lease)
                if lease == 77:
                    ready.set()

        commands = TestCommands()
        log = io.StringIO()
        events = []
        client = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        client.check_hostname = False
        client.verify_mode = ssl.CERT_NONE
        client.minimum_version = client.maximum_version = ssl.TLSVersion.TLSv1_2
        client.set_ciphers(dbgserver.CIPHER)
        client.set_psk_client_callback(lambda _: (dbgserver.IDENTITY, key))
        left, right = socket.socketpair()
        left.settimeout(2)
        right.settimeout(2)
        errors = []

        def accept():
            with left:
                try:
                    with dbgserver.server_context(key).wrap_socket(left, server_side=True) as channel:
                        dbgserver.receive(channel, log, commands, on_event=events.append)
                except (OSError, ValueError) as exc:
                    errors.append(exc)

        worker = threading.Thread(target=accept)
        worker.start()
        try:
            with right, client.wrap_socket(right) as channel, channel.makefile("rb") as results:
                channel.sendall(b'{"type":"hello","protocol":1}\n{"type":"permission","lease":77}\n')
                self.assertTrue(ready.wait(2))
                self.assertTrue(commands.submit("snapshot"))
                self.assertEqual(results.readline(64), b"run 1 77 snapshot\n")
                channel.sendall(b'{"type":"result","id":1,"status":"done"}\n')
        finally:
            worker.join(4)
        self.assertFalse(worker.is_alive())
        self.assertFalse(errors)
        self.assertFalse(commands.submit("snapshot"))
        self.assertEqual([event["type"] for event in events], ["hello", "permission", "result"])
        self.assertEqual([json.loads(line)["type"] for line in log.getvalue().splitlines()], ["permission", "result"])

    @unittest.skipUnless(getattr(ssl, "HAS_PSK", False), "OpenSSL PSK support required")
    def test_library_can_stop_while_peer_has_not_completed_tls(self):
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as reserved:
            reserved.bind(("127.0.0.1", 0))
            endpoint = reserved.getsockname()
        with patch.object(dbgserver, "listen_address", return_value=endpoint):
            server = dbgserver.DebugServer(*endpoint, bytes(range(16)))
        states = Queue()
        worker = threading.Thread(target=server.run, kwargs={"on_status": states.put})
        worker.start()
        try:
            self.assertEqual(states.get(timeout=2), dbgserver.Status.LISTENING)
            with socket.create_connection(endpoint, timeout=2):
                self.assertEqual(states.get(timeout=2), dbgserver.Status.PAIRING)
                server.stop()
                worker.join(1)
                self.assertFalse(worker.is_alive())
                self.assertFalse(server.submit("snapshot"))
        finally:
            server.stop()
            worker.join(3)

    @unittest.skipUnless(getattr(ssl, "HAS_PSK", False), "OpenSSL PSK support required")
    def test_numeric_pairing_stops_listening_after_expiry(self):
        with patch.object(dbgserver, "listen_address", return_value=("127.0.0.1", 0)):
            server = dbgserver.DebugServer("127.0.0.1", 0, b"012345")
        states = []
        with patch.object(dbgserver, "CODE_TTL_SECONDS", 0):
            server.run(on_status=states.append)
        self.assertEqual(states, [dbgserver.Status.LISTENING, dbgserver.Status.CODE_EXPIRED])

    @unittest.skipUnless(getattr(ssl, "HAS_PSK", False), "OpenSSL PSK support required")
    def test_pairing_requires_correct_identity_and_key(self):
        key = bytes(range(16))
        context = dbgserver.server_context(key)
        for identity, client_key in ((dbgserver.IDENTITY, key), ("other", key), (dbgserver.IDENTITY, bytes(16))):
            with self.subTest(identity=identity, match=client_key == key):
                client = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
                client.check_hostname = False
                client.verify_mode = ssl.CERT_NONE
                client.minimum_version = client.maximum_version = ssl.TLSVersion.TLSv1_2
                client.set_ciphers(dbgserver.CIPHER)
                client.set_psk_client_callback(lambda _: (identity, client_key))
                left, right = socket.socketpair()
                outcome = []

                def accept():
                    with left:
                        left.settimeout(3)
                        try:
                            with context.wrap_socket(left, server_side=True) as channel:
                                outcome.append(channel.recv(3))
                        except OSError:
                            outcome.append(None)

                worker = threading.Thread(target=accept)
                worker.start()
                with right:
                    right.settimeout(3)
                    if identity == dbgserver.IDENTITY and client_key == key:
                        with client.wrap_socket(right) as channel:
                            channel.sendall(b"ok\n")
                    else:
                        # Windows can surface the rejected handshake as a reset before the TLS alert arrives.
                        with self.assertRaises((ssl.SSLError, ConnectionResetError)):
                            client.wrap_socket(right)
                worker.join(4)
                self.assertEqual(outcome, [b"ok\n" if identity == dbgserver.IDENTITY and client_key == key else None])

if __name__ == "__main__":
    unittest.main()
