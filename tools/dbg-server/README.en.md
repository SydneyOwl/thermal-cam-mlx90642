# MLX90642 remote debug receiver

[简体中文](README.md)

On Windows, double-click [DBG-Server.cmd](DBG-Server.cmd) for the GUI. For the command line, run `python dbgserver.py --bind 192.0.2.23 --port 8765`. Replace the example address `192.0.2.23` throughout with the computer's IPv4 address on the same subnet as the camera. See the [firmware guide](../../docs/connectivity.md#局域网远程调试) for pairing and the command list.

## Python library

[dbgserver_lib.py](dbgserver_lib.py) provides a TLS-PSK listener, diagnostic message validation, JSONL logging and a command queue with per-session authorization. Add this directory to the Python module search path to import it. Use Python 3.13 or later with OpenSSL TLS-PSK support.

```python
from getpass import getpass
from dbgserver_lib import DEFAULT_PORT, DebugServer, pairing_key

key = pairing_key(getpass("Enter the six-digit pairing code from the camera: "))
server = DebugServer("192.0.2.23", DEFAULT_PORT, key, log_path="diagnostics.jsonl")
try:
    server.run(on_status=lambda status: print(status.value), on_event=print)
except KeyboardInterrupt:
    pass
finally:
    server.stop()
```

`run()` blocks and calls the callbacks on the calling thread. A desktop app can run the listener in a worker thread and call `submit("snapshot")` or `stop()` from the UI thread. `submit()` returns `True` only when the connected camera has granted permission and the queue has space. `on_send(request_id, operation)` reports that the request was sent. A later `result` event reports the outcome. Create a new `DebugServer` each time you start listening.

Enter all six digits shown on the camera, including leading zeros. Diagnostic logs stay on the local computer. Review them before sharing.
