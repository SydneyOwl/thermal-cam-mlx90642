# MLX90642 远程调试接收端

[English](README.en.md)

Windows 双击 [DBG-Server.cmd](DBG-Server.cmd) 启动图形界面。命令行运行 `python dbgserver.py --bind 192.0.2.23 --port 8765`。本页的 `192.0.2.23` 是示例地址，请换成电脑与仪器同一子网的 IPv4。配对步骤和指令表见[固件说明](../../docs/connectivity.md#局域网远程调试)。

## Python 库

[dbgserver_lib.py](dbgserver_lib.py) 提供 TLS-PSK 监听、诊断报文校验、JSONL 保存和按会话授权的指令队列。把本目录加入 Python 的模块搜索路径后，可直接导入。运行时需要支持 OpenSSL TLS-PSK 的 Python 3.13 或更新版本。

```python
from getpass import getpass
from dbgserver_lib import DEFAULT_PORT, DebugServer, pairing_key

key = pairing_key(getpass("仪器配对码（6 位数字）: "))
server = DebugServer("192.0.2.23", DEFAULT_PORT, key, log_path="diagnostics.jsonl")
try:
    server.run(on_status=lambda status: print(status.value), on_event=print)
except KeyboardInterrupt:
    pass
finally:
    server.stop()
```

`run()` 阻塞并在调用线程中触发回调。桌面程序可在线程中运行监听，并由界面线程调用 `submit("snapshot")` 或 `stop()`。只有当前仪器已授权且队列有空间时，`submit()` 才返回 `True`。`on_send(request_id, operation)` 报告请求已发给仪器，实际执行结果由随后收到的 `result` 事件报告。每次开始监听创建一个新的 `DebugServer`。

输入仪器屏幕显示的 6 位数字，保留前导零。诊断日志仅保存在本机，分享前请检查内容。
