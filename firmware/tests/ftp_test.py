"""Exercise the firmware FTP state machine on loopback and a disposable card."""
from contextlib import contextmanager
from ftplib import FTP, error_perm, error_temp, parse229
from io import BytesIO
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import shutil

HOST = "127.0.0.1"
EXE = Path(".pio/host/ftp-test.exe").resolve()

@contextmanager
def server():
    with tempfile.TemporaryDirectory(dir=EXE.parent) as tmp:
        root = Path(tmp)
        card = root / "card"
        card.mkdir()
        with socket.socket() as probe:
            probe.bind((HOST, 0))
            port = probe.getsockname()[1]
        proc = subprocess.Popen([EXE, str(port)], cwd=root, stdout=subprocess.PIPE, text=True)
        try:
            assert proc.stdout.readline().strip() == "ready"
            yield root, card, port
        finally:
            (root / "stop").touch()
            try:
                assert proc.wait(timeout=6) == 0
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
                proc.stdout.close()

def connect(port):
    ftp = FTP(timeout=6)
    ftp.connect(HOST, port)
    return ftp

def reject(fn):
    try:
        fn()
    except (error_perm, error_temp):
        return
    raise AssertionError("unexpected success")

def get(ftp, name, start=None):
    out = BytesIO()
    ftp.retrbinary("RETR " + name, out.write, rest=start)
    return out.getvalue()

with server() as (root, card, port), connect(port) as ftp:
    reject(lambda: ftp.delete("x"))
    reject(lambda: ftp.login("mlx", "bad"))
    ftp.login("mlx", "01234567")
    assert ftp.pwd() == "/"
    assert "UTF8" in ftp.sendcmd("FEAT")
    ftp.sendcmd("OPTS UTF8 ON")
    ftp.mkd("thermal-cam")
    ftp.mkd("/export")
    ftp.mkd("export/photos")
    ftp.mkd("/export/charts")
    ftp.cwd("export/photos")
    assert ftp.pwd() == "/export/photos"
    payload = bytes(range(256))*4097
    name = "test data.csv"
    ftp.storbinary("STOR " + name, BytesIO(payload))
    assert (card / "export/photos" / name).read_bytes() == payload
    assert ftp.size(name) == len(payload)
    assert get(ftp, name) == payload
    assert get(ftp, name, 8123) == payload[8123:]
    assert dict(ftp.mlsd())[name]["type"] == "file"
    assert name in ftp.nlst()
    assert name in ftp.sendcmd("MLST " + name)
    ftp.storbinary("STOR " + name, BytesIO(b"tail"), rest=1234)
    saved = payload[:1234]+b"tail"
    assert get(ftp, name) == saved
    # FileZilla opens a separate control session for transfers.
    with connect(port) as second:
        second.login("mlx", "01234567")
        assert get(second, "/export/photos/" + name) == saved
        second.quit()
    # An interrupted overwrite should leave the old file intact.
    sock = ftp.transfercmd("STOR " + name)
    sock.sendall(payload[:18000])
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("HH", 1, 0))
    sock.close()
    reject(ftp.voidresp)
    assert get(ftp, name) == saved
    assert not list(card.glob("F*.TMP"))
    ftp.rename(name, "/thermal-cam/download.csv")
    ftp.cwd("..")
    assert ftp.pwd() == "/export"
    ftp.rmd("photos")
    ftp.cwd("/")
    assert set(ftp.nlst()) == {"export", "thermal-cam"}
    ftp.storbinary("STOR zero", BytesIO())
    assert not get(ftp,"zero")
    ftp.delete("zero")
    ftp.delete("thermal-cam/download.csv")
    ftp.rmd("thermal-cam")
    for folder in ("../bad", "a\\b", "/export/../../bad", "C:/bad", "test.", "a"*256):
        reject(lambda: ftp.mkd(folder))
    reject(lambda: ftp.rmd("/"))
    reject(lambda: ftp.rmd("/export/charts/.."))
    reject(lambda: ftp.sendcmd("PORT 127,0,0,1,8,8"))
    reject(lambda: ftp.sendcmd("SITE FORMAT"))
    # Explicit EPSV mode with a binary upload, plus a conventional LIST.
    addr = parse229(ftp.sendcmd("EPSV"), ftp.sock.getpeername())
    with socket.create_connection(addr, timeout=5) as data:
        assert ftp.sendcmd("STOR export/charts/test.png").startswith("150")
        data.sendall(payload)
    ftp.voidresp()
    assert get(ftp, "export/charts/test.png") == payload
    rows = []
    ftp.retrlines("LIST -a", rows.append)
    assert any(row.endswith(" export") for row in rows)
    if shutil.which("curl.exe"):
        fetched = subprocess.check_output(["curl.exe", "-q", "--noproxy", "*", "--fail", "--silent",
                                           "--max-time", "10", "--user", "mlx:01234567",
                                           f"ftp://{HOST}:{port}/export/charts/test.png"])
        assert fetched == payload
        print("PASS: curl FTP binary download")
    ftp.quit()
    print("PASS: FTP login, PASV/EPSV, LIST/MLSD, parallel control sessions, binary round trips,"
          " REST, interrupted overwrite, rename, delete, path restrictions")

with server() as (root, card, port), connect(port) as ftp:
    (root / "deny").touch()
    reject(lambda: ftp.login("mlx", "01234567"))
    assert ftp.sock.recv(1) == b""
with server() as (root, card, port), connect(port) as ftp:
    for _ in range(5):
        reject(lambda: ftp.login("mlx", "wrong"))
    assert ftp.sock.recv(1) == b""
print("PASS: on-device denial and five-failure lockout")
