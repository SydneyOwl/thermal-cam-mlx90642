"""Windows desktop receiver for MLX90642 remote debugging."""
from datetime import datetime
from pathlib import Path
from queue import Empty, Full, Queue
import socket
import ssl
from threading import Thread
import tkinter as tk
from tkinter import filedialog, ttk

from dbgserver_lib import DebugServer, DEFAULT_PORT, ListenError, LogError, Status, listen_address, pairing_key

COMMAND_NAMES = {
    "snapshot": "采集诊断快照",
    "logs-normal": "恢复常规日志",
    "logs-warnings": "优先显示警告",
}
REPLY_NAMES = {
    "done": "已完成",
    "read-only": "仪器处于只读模式", "busy": "设备忙", "duplicate": "重复请求",
}
STATUS_NAMES = {
    Status.LISTENING: "等待仪器连接",
    Status.PAIRING: "正在配对",
    Status.PAIR_FAILED: "配对失败，等待重连",
    Status.SESSION_ERROR: "连接中断或报文无效，等待重连",
    Status.DISCONNECTED: "仪器已断开，等待重连",
    Status.CODE_EXPIRED: "配对码已过期",
}
BACKGROUND, PANEL, INK, MUTED = "#eef2f7", "#ffffff", "#142536", "#4d6276"
BLUE, GREEN, AMBER = "#1d5ca8", "#16634f", "#92520a"
LOG_LIMIT = 800

def local_addresses():
    try:
        addresses = socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET, socket.SOCK_STREAM)
    except OSError:
        return ()
    local = set()
    for address in addresses:
        try:
            host, _ = listen_address(address[4][0], DEFAULT_PORT)
        except ValueError:
            continue
        local.add(host)
    return tuple(sorted(local, key=lambda ip: (ip.startswith("169.254."), socket.inet_aton(ip))))

def run_server(server, messages):
    def send(kind, value):
        while not server.stopping:
            try:
                messages.put((kind, value), timeout=0.05)
                return
            except Full:
                continue

    try:
        server.run(on_status=lambda status: send("status", status),
                   on_event=lambda event: send("event", event),
                   on_send=lambda request_id, operation: send("sent", (request_id, operation)))
    except (ListenError, LogError) as exc:
        send("error", str(exc))
    except OSError:
        send("error", "接收端连接已不可用。")

class App:
    def __init__(self, root):
        self.root = root
        self.worker = None
        self.server = None
        self.messages = Queue(maxsize=256)
        self.path = None
        self.closing = False
        self.failed = False
        self.request_names = {}
        self.rows = 0
        self.addr = tk.StringVar()
        self.port = tk.StringVar(value=str(DEFAULT_PORT))
        self.key = tk.StringVar()
        self.reveal = tk.BooleanVar()
        self.output = tk.StringVar(value="仅在窗口中显示")
        self.stats = [tk.StringVar(value="—") for _ in range(4)]
        root.title("MLX90642 远程调试接收端")
        root.geometry("1080x700")
        root.minsize(880, 610)
        root.configure(background=BACKGROUND)
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.style()
        self.draw()
        self.status("未开始监听")
        root.after(40, self.poll)

    def style(self):
        style = ttk.Style(self.root)
        style.theme_use("clam")
        style.configure(".", font=("Segoe UI", 10), foreground=INK)
        style.configure("TFrame", background=BACKGROUND)
        style.configure("TLabel", background=BACKGROUND)
        style.configure("Panel.TFrame", background=PANEL)
        style.configure("Panel.TLabel", background=PANEL)
        style.configure("Muted.TLabel", background=PANEL, foreground=MUTED)
        style.configure("Title.TLabel", font=("Segoe UI", 21, "bold"))
        style.configure("Section.TLabel", background=PANEL, font=("Segoe UI", 11, "bold"))
        style.configure("Metric.TLabel", background=PANEL, font=("Segoe UI", 15, "bold"))
        style.configure("Panel.TCheckbutton", background=PANEL)
        style.configure("TButton", padding=(10, 6))
        style.configure("Accent.TButton", background=BLUE, foreground="#ffffff", bordercolor=BLUE)
        style.map("Accent.TButton", background=[("disabled", "#9bb1c7"), ("active", "#174a8d")])

    def draw(self):
        shell = ttk.Frame(self.root, padding=(22, 15))
        shell.pack(expand=True, fill="both")
        header = ttk.Frame(shell)
        header.pack(fill="x", pady=(0, 12))
        ttk.Label(header, text="MLX90642 远程调试", style="Title.TLabel").pack(side="left")
        self.badge = tk.Label(header, font=("Segoe UI", 10, "bold"), padx=12, pady=6)
        self.badge.pack(side="right")

        config = ttk.Frame(shell, padding=14, style="Panel.TFrame")
        config.pack(fill="x", pady=(0, 10))
        config.columnconfigure(2, weight=1)
        for col, label in enumerate(("电脑 IPv4", "端口", "仪器配对码")):
            ttk.Label(config, text=label, style="Muted.TLabel").grid(row=0, column=col, sticky="w", pady=(0, 5))
        addresses = local_addresses()
        self.addr_box = ttk.Combobox(config, textvariable=self.addr, values=addresses, width=19)
        if len(addresses) == 1:
            self.addr.set(addresses[0])
        self.port_box = ttk.Entry(config, textvariable=self.port, width=8)
        self.key_box = ttk.Entry(config, textvariable=self.key, show="•", width=29)
        self.inputs = (self.addr_box, self.port_box, self.key_box)
        for col, entry in enumerate(self.inputs):
            entry.grid(row=1, column=col, sticky="ew", padx=(0, 10), ipady=3)
        self.show_key = ttk.Checkbutton(config, text="显示", variable=self.reveal, style="Panel.TCheckbutton",
                                        command=self.toggle_key)
        self.show_key.grid(row=1, column=3, sticky="w", padx=(0, 14))
        self.toggle = ttk.Button(config, text="开始监听", style="Accent.TButton", command=self.toggle_listener)
        self.toggle.grid(row=1, column=4, sticky="ew")
        files = ttk.Frame(config, style="Panel.TFrame")
        files.grid(row=2, column=0, columnspan=5, sticky="ew", pady=(10, 0))
        self.pick_file = ttk.Button(files, text="选择 JSONL…", command=self.choose_path)
        self.pick_file.pack(side="left")
        self.clear_file = ttk.Button(files, text="取消保存", command=lambda: self.set_path(None), state="disabled")
        self.clear_file.pack(side="left", padx=6)
        ttk.Label(files, textvariable=self.output, style="Muted.TLabel").pack(side="left", padx=4)

        metrics = ttk.Frame(shell)
        metrics.pack(fill="x", pady=(0, 10))
        for index, (name, value) in enumerate(zip(("采集 / 显示 FPS", "探头错误", "内部内存", "日志丢弃"), self.stats)):
            card = ttk.Frame(metrics, padding=(12, 9), style="Panel.TFrame")
            metrics.columnconfigure(index, weight=1, uniform="metric")
            card.grid(row=0, column=index, sticky="ew", padx=(0, 8 if index < 3 else 0))
            ttk.Label(card, text=name, style="Muted.TLabel").pack(anchor="w")
            ttk.Label(card, textvariable=value, style="Metric.TLabel").pack(anchor="w", pady=(1, 0))

        body = ttk.Frame(shell)
        body.pack(fill="both", expand=True)
        logs = ttk.Frame(body, padding=12, style="Panel.TFrame")
        logs.pack(side="left", fill="both", expand=True, padx=(0, 10))
        toolbar = ttk.Frame(logs, style="Panel.TFrame")
        toolbar.pack(fill="x", pady=(0, 8))
        ttk.Label(toolbar, text="实时诊断", style="Section.TLabel").pack(side="left")
        ttk.Button(toolbar, text="清空显示", command=self.clear_view).pack(side="right")
        self.log = tk.Text(logs, wrap="char", width=1, height=1, font=("Segoe UI", 10), borderwidth=0,
                           bg="#152334", fg="#dce7f3", padx=12, pady=9, state="disabled")
        scroll = ttk.Scrollbar(logs, command=self.log.yview)
        scroll.pack(side="right", fill="y")
        self.log.configure(yscrollcommand=scroll.set)
        self.log.pack(side="left", fill="both", expand=True)
        for tag, color in {"状态": "#95c5ff", "回执": "#a3e5d2",
                           "指令": "#c4d6ff", "异常": "#ffd08a"}.items():
            self.log.tag_configure(tag, foreground=color)

        actions = ttk.Frame(body, padding=12, style="Panel.TFrame")
        actions.pack(side="right", fill="y")
        ttk.Label(actions, text="执行指令", style="Section.TLabel").pack(anchor="w", pady=(1, 8))
        self.permission = ttk.Label(actions, style="Muted.TLabel", wraplength=186, justify="left")
        self.permission.pack(anchor="w", pady=(0, 10), fill="x")
        self.buttons = {}
        for operation, name in COMMAND_NAMES.items():
            button = ttk.Button(actions, text=name, width=21, command=lambda op=operation: self.submit(op))
            button.pack(fill="x", pady=(0, 7))
            self.buttons[operation] = button
        self.allow(False)

    def status(self, text, color=MUTED):
        self.badge.configure(text=text, foreground=color, background=PANEL)

    def allow(self, permitted):
        self.permission.configure(text="仪器已授权执行" if permitted else "请在仪器上点「允许执行 5 分钟」")
        for button in self.buttons.values():
            button.configure(state="normal" if permitted else "disabled")

    def toggle_key(self):
        self.key_box.configure(show="" if self.reveal.get() else "•")

    def set_path(self, path):
        self.path = path
        label = path.name if path else ""
        if len(label) > 45:
            label = label[:45] + "…"
        self.output.set(f"追加到 {label}" if path else "仅在窗口中显示")
        self.clear_file.configure(state="normal" if path else "disabled")

    def choose_path(self):
        path = filedialog.asksaveasfilename(parent=self.root, title="追加诊断日志",
                                          defaultextension=".jsonl", filetypes=[("JSONL", "*.jsonl")],
                                          confirmoverwrite=False)
        if path:
            self.set_path(Path(path))

    def toggle_listener(self):
        if self.closing:
            return
        if self.worker is not None:
            self.server.stop()
            self.allow(False)
            self.status("正在停止")
            self.toggle.configure(state="disabled")
            return
        try:
            address, port = listen_address(self.addr.get().strip(), int(self.port.get()))
        except ValueError:
            self.report_error("请填写电脑的局域网 IPv4 地址和有效端口")
            return
        try:
            server = DebugServer(address, port, pairing_key(self.key.get()), log_path=self.path)
        except ValueError as exc:
            self.report_error(str(exc))
            return
        except ssl.SSLError:
            self.report_error("当前 Python 的 OpenSSL 无法启用 TLS-PSK")
            return
        self.failed = False
        self.reset_session()
        self.reveal.set(False)
        self.toggle_key()
        self.server = server
        self.worker = Thread(target=run_server, args=(server, self.messages))
        self.worker.start()
        self.status("正在启动", BLUE)
        self.append("状态", f"监听地址 {address}:{port}")
        self.set_running(True)

    def set_running(self, running):
        state = "disabled" if running else "normal"
        for control in (*self.inputs, self.show_key, self.pick_file):
            control.configure(state=state)
        self.clear_file.configure(state="normal" if self.path and not running else "disabled")
        self.toggle.configure(text="停止监听" if running else "开始监听", state="normal")

    def reset_session(self):
        self.request_names.clear()
        self.allow(False)
        for value in self.stats:
            value.set("—")

    def report_error(self, message):
        self.failed = True
        self.status("监听异常", AMBER)
        self.append("异常", message)

    def submit(self, operation):
        if self.server is None or not self.server.submit(operation):
            self.append("异常", "指令未提交，请检查仪器授权或稍后再试。")

    def append(self, category, text):
        following = self.log.yview()[1] >= 0.99
        self.log.configure(state="normal")
        self.log.insert("end", f"{datetime.now():%H:%M:%S}  {category}  {text}\n", category)
        self.rows += 1
        if self.rows > LOG_LIMIT:
            self.log.delete("1.0", "2.0")
            self.rows = LOG_LIMIT
        if following:
            self.log.see("end")
        self.log.configure(state="disabled")

    def clear_view(self):
        self.log.configure(state="normal")
        self.log.delete("1.0", "end")
        self.log.configure(state="disabled")
        self.rows = 0

    def show_event(self, event):
        name = event["type"]
        if name == "hello":
            self.reset_session()
            if self.server is not None and not self.server.stopping:
                self.status("已连接 · 只读", BLUE)
            self.append("状态", "已连接，默认只读")
        elif name == "permission":
            granted = bool(event["lease"])
            if self.server is not None and not self.server.stopping:
                self.allow(granted)
                self.status("已连接 · 可执行" if granted else "已连接 · 只读", GREEN if granted else BLUE)
            self.append("状态", "仪器已授权执行" if granted else "执行权限已撤销")
        elif name == "log":
            free = f"{event['heap_internal']/1024:.0f} KiB"
            fps = f"{event['capture_fps10']/10:.1f} / {event['display_fps10']/10:.1f}"
            values = (fps, str(event["probe_errors"]), free, str(event["log_dropped"]))
            for variable, value in zip(self.stats, values):
                variable.set(value)
            self.append("诊断", f"{event['hz']} Hz · {fps} FPS · "
                        f"探头错误 {event['probe_errors']} · 跳过显示 {event['display_skipped']} · "
                        f"录像 {event['recorded']} 帧 / 丢弃 {event['record_dropped']} · "
                        f"OTA {event['ota']} · 堆 {free} / 最大块 {event['heap_largest']/1024:.0f} KiB")
        elif name == "result":
            request_id = event["id"]
            operation = self.request_names.get(request_id, "")
            status = event["status"]
            details = [f"#{request_id}", COMMAND_NAMES.get(operation, ""), REPLY_NAMES[status]]
            self.append("回执", " · ".join(filter(None, details)))
            self.request_names.pop(request_id, None)

    def poll(self):
        for _ in range(80):
            try:
                kind, value = self.messages.get_nowait()
            except Empty:
                break
            if kind == "status":
                self.reset_session()
                label = STATUS_NAMES[value]
                if self.server is not None and not self.server.stopping:
                    expired = value == Status.CODE_EXPIRED
                    self.status(label, AMBER if expired else MUTED)
                    if expired:
                        self.failed = True
                self.append("状态", label)
            elif kind == "event":
                self.show_event(value)
            elif kind == "sent":
                request_id, operation = value
                self.request_names[request_id] = operation
                self.append("指令", f"#{request_id}  {COMMAND_NAMES[operation]}")
            elif kind == "error":
                self.report_error(value)
        if self.worker is not None and not self.worker.is_alive() and self.messages.empty():
            self.worker = None
            self.server = None
            self.reset_session()
            self.set_running(False)
            if not self.failed:
                self.status("未开始监听")
        if self.closing and self.worker is None:
            self.root.destroy()
        else:
            self.root.after(40, self.poll)

    def close(self):
        self.closing = True
        if self.server is not None:
            self.server.stop()
        self.allow(False)

def main():
    root = tk.Tk()
    App(root)
    root.mainloop()

if __name__ == "__main__":
    main()
