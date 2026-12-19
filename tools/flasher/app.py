"""Windows Tk client. Only a user action can enumerate or open a serial port."""
from datetime import datetime
import json
from pathlib import Path
import queue
import re
import subprocess
import sys
import threading
import tkinter as tk
from tkinter import filedialog, font, messagebox, ttk

from upgrade import latest, load_image, platformio
from windows import enable_dpi, enable_drop

BASE = Path(__file__).resolve().parent
HOME = Path(sys.executable).parent if getattr(sys, "frozen", False) else BASE
INK, MUTED, TEAL = "#15283D", "#52677C", "#00776D"
BG, WHITE, LINE = "#F3F6F9", "#FFFFFF", "#DCE4EB"
MINT, RED = "#E3F5F0", "#B33435"


def release_dir():
    for folder in (HOME, *list(HOME.parents)[:3]):
        if (folder / "firmware" / "release").is_dir():
            return folder / "firmware" / "release"
    return HOME


def worker(args, events):
    """Run the local PlatformIO interpreter without importing its packages into Tk."""
    python = platformio() / "penv" / "Scripts" / "python.exe"
    try:
        if not python.is_file():
            raise FileNotFoundError(f"找不到 PlatformIO 的 Python，请检查 {python}")
        cmd = [str(python), "-I", "-B", "-u", "-X", "utf8", str(BASE / "upgrade.py"), *args]
        with subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, encoding="utf-8", errors="replace",
                              creationflags=subprocess.CREATE_NO_WINDOW) as child:
            for line in child.stdout:
                line = line.strip()
                if line.startswith("@@"):
                    events.put(json.loads(line[2:]))
                elif line:
                    match = re.search(r"Writing at .*?\((\d+)\s*%\)", line)
                    if match:
                        events.put(dict(event="progress", percent=18 + int(match[1]) * 53 // 100,
                                        text="正在写入应用，请勿断开 USB"))
                    else:
                        events.put(dict(event="log", text=line))
            code = child.wait()
    except Exception as exc:
        events.put(dict(event="error", text=str(exc)))
        code = -1
    events.put(dict(event="done", code=code))


class App:
    def __init__(self, root, initial=None, runner=worker):
        self.root, self.runner = root, runner
        self.events = queue.Queue()
        self.image = self.path = self.job = self.tool = self.result = None
        self.ports, self.history = [], []
        self.error = ""
        self.confirming = False
        self.percent = 0
        self.log_window = None
        self.scale = min(root.winfo_fpixels("1i") / 96, (root.winfo_screenheight() - 90) / 600)
        root.title("热像仪固件升级  ·  MLX90642")
        root.configure(bg=BG)
        root.resizable(False, False)
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.style()
        self.layout()
        root.update_idletasks()
        w, h = root.winfo_reqwidth(), root.winfo_reqheight()
        root.geometry(f"+{max(0, (root.winfo_screenwidth()-w)//2)}+{max(0, (root.winfo_screenheight()-h)//2-25)}")
        if not enable_drop(root, self.load):
            self.log("文件拖放不可用，请点击「选择文件」。")
        self.log("仅升级应用。点击「刷新」前不会查找串口。")
        self.load(initial or latest(release_dir()))
        self.run("check")
        self.poll_id = root.after(50, self.poll)

    def px(self, n):
        return round(n * self.scale)

    def font(self, size=14, bold=False):
        return ("Microsoft YaHei UI", -self.px(size), "bold" if bold else "normal")

    def style(self):
        s = ttk.Style(self.root)
        s.theme_use("clam")
        self.root.option_add("*TCombobox*Listbox.font", self.font())
        self.root.option_add("*TCombobox*Listbox.selectBackground", TEAL)
        s.configure("TCombobox", padding=self.px(8), arrowsize=self.px(18), bordercolor=LINE, background=WHITE,
                    lightcolor=WHITE, darkcolor=WHITE, arrowcolor=MUTED, selectbackground=WHITE,
                    selectforeground=INK)
        s.map("TCombobox", fieldbackground=[("readonly", WHITE)], foreground=[("disabled", MUTED), ("readonly", INK)],
              bordercolor=[("focus", TEAL)], selectbackground=[("readonly", WHITE)])

    def label(self, parent, text, size=14, color=INK, bold=False, **kwargs):
        return tk.Label(parent, text=text, font=self.font(size, bold), bg=parent["bg"],
                        fg=color, bd=0, padx=0, pady=0, anchor="w", **kwargs)

    def button(self, parent, title, action, primary=False):
        button = tk.Button(parent, text=title, command=action, cursor="hand2", relief="flat",
                           font=self.font(15 if primary else 13, True), bd=0,
                           bg=TEAL if primary else "#EAF0F5", fg=WHITE if primary else INK,
                           activebackground="#005E55" if primary else "#CDDDE6",
                           activeforeground=WHITE if primary else INK, disabledforeground="#72869A",
                           highlightthickness=0, padx=self.px(16), pady=self.px(7))
        normal = button["background"]
        button.bind("<Enter>", lambda e: button.configure(bg=button["activebackground"])
                    if button["state"] == "normal" else None)
        button.bind("<Leave>", lambda e: button.configure(bg=normal)
                    if button["state"] == "normal" else None)
        return button

    def row(self, parent, top=0, side=0, bottom=0, bg=None):
        f = tk.Frame(parent, bg=bg or parent["bg"])
        f.pack(fill="x", padx=self.px(side), pady=(self.px(top), self.px(bottom)))
        return f

    def card(self, top=14):
        card = self.row(self.root, top, 24, bg=WHITE)
        card.configure(highlightthickness=1, highlightbackground=LINE)
        return self.row(card, 17, 20, 17)

    def layout(self):
        p = self.px
        # This spacer also fixes the width when a file has a very long name.
        tk.Frame(self.root, width=p(640), height=1, bg=BG).pack()
        head = self.row(self.root, 20, 24, 3)
        icon = BASE / ("mark.png" if getattr(sys, "frozen", False) else "build/mark.png")
        if icon.is_file():
            self.icon = tk.PhotoImage(file=str(icon))
        else:
            from build import mark
            self.icon = tk.PhotoImage(data=mark(192))
        self.root.iconphoto(True, self.icon)
        tile = self.icon.subsample(max(1, round(self.icon.width() / p(46))))
        self.tile = tile
        tk.Label(head, image=tile, bd=0, bg=BG).pack(side="left", padx=(0, p(13)))
        titles = tk.Frame(head, bg=BG)
        titles.pack(side="left")
        self.label(titles, "热像仪固件升级", 21, bold=True).pack(anchor="w")
        self.label(titles, "MLX90642   /   ESP32-S3   ·   16 MB", 12, MUTED).pack(anchor="w", pady=(p(2), 0))
        self.tool_label = self.label(head, "正在检查工具链", 12, MUTED)
        self.tool_label.pack(side="right")

        card = self.card(19)
        line = self.row(card)
        self.label(line, "固件文件", 16, bold=True).pack(side="left")
        self.label(line, "可拖入 ZIP / BIN", 12, MUTED).pack(side="left", padx=p(12))
        self.valid = self.label(line, "", 12, TEAL, True)
        self.valid.pack(side="right")
        line = self.row(card, 13)
        self.choose = self.button(line, "选择文件", self.browse)
        self.choose.pack(side="right")
        self.filename = self.label(line, "拖入 ZIP 或 BIN 文件", 14, bold=True)
        self.filename.pack(anchor="w")
        self.meta = self.label(line, "支持 USB 固件包、应用镜像和完整镜像", 12, MUTED)
        self.meta.pack(anchor="w", pady=(p(4), 0))

        card = self.card()
        line = self.row(card)
        self.label(line, "目标设备", 16, bold=True).pack(side="left")
        self.label(line, "仅显示乐鑫原生 USB 串口", 12, MUTED).pack(side="right")
        line = self.row(card, 13)
        self.ports_box = ttk.Combobox(line, state="readonly", font=self.font(13), width=22)
        self.ports_box.set("连接屏幕板后点击刷新")
        self.ports_box.pack(side="left", fill="x", expand=True)
        self.ports_box.bind("<<ComboboxSelected>>", self.selected)
        self.refresh = self.button(line, "刷新", self.refresh_ports)
        self.refresh.pack(side="left", padx=(p(8), p(20)))
        self.label(line, "波特率", 13, MUTED).pack(side="left", padx=(0, p(8)))
        self.baud = ttk.Combobox(line, state="readonly", font=self.font(13), width=8, values=("460800", "115200"))
        self.baud.current(0)
        self.baud.pack(side="right")

        note = self.row(self.root, 14, 24, bg=MINT)
        line = self.row(note, 13, 17, 13)
        self.label(line, "仅更新应用，保留触摸校准和设备设置", 14, TEAL, True).pack(anchor="w")
        self.label(line, "刷写前请停止录像、关闭串口监视器。升级期间请保持 USB 连接。", 12, "#36695F").pack(anchor="w", pady=(p(4), 0))

        status = self.row(self.root, 21, 24)
        self.count = self.label(status, "0%", 13, MUTED, True)
        self.count.pack(side="right")
        self.status = self.label(status, "等待选择设备", 14, bold=True)
        self.status.pack(side="left")
        track = tk.Frame(self.root, bg="#DBE4EC", height=p(7))
        track.pack(fill="x", padx=p(24), pady=(p(11), p(21)))
        self.bar = tk.Frame(track, bg=TEAL)
        self.bar.place(x=0, y=0, relheight=1, relwidth=0)
        foot = self.row(self.root, 0, 24, 21)
        self.logs = self.button(foot, "查看日志", self.show_log)
        self.logs.pack(side="left")
        self.start = self.button(foot, "开始升级", self.confirm, primary=True)
        self.start.configure(width=13)
        self.start.pack(side="right")

    def log(self, text):
        line = f"{datetime.now():%H:%M:%S}   {text}\n"
        self.history.append(line)
        if self.log_window is not None:
            self.log_text.configure(state="normal")
            self.log_text.insert("end", line)
            self.log_text.see("end")
            self.log_text.configure(state="disabled")

    def show_log(self):
        if self.log_window is not None:
            self.log_window.lift()
            return
        top = self.log_window = tk.Toplevel(self.root, bg=BG)
        top.title("升级日志")
        def close():
            self.log_window = None
            top.destroy()
        def copy():
            self.root.clipboard_clear()
            self.root.clipboard_append("".join(self.history))
            copy_btn.configure(text="已复制")
            top.after(1500, lambda: copy_btn.configure(text="复制日志"))
        top.protocol("WM_DELETE_WINDOW", close)
        copy_btn = self.button(top, "复制日志", copy)
        copy_btn.pack(side="bottom", anchor="e", padx=12, pady=12)
        scroll = ttk.Scrollbar(top)
        scroll.pack(side="right", fill="y")
        self.log_text = tk.Text(top, height=21, width=80, font=self.font(13), wrap="word", padx=12,
                                pady=10, fg=INK, relief="flat", yscrollcommand=scroll.set)
        scroll.configure(command=self.log_text.yview)
        self.log_text.pack(fill="both", expand=True)
        self.log_text.insert("end", "".join(self.history))
        self.log_text.see("end")
        self.log_text.configure(state="disabled")

    def browse(self):
        file = filedialog.askopenfilename(parent=self.root, title="选择热像仪固件",
            initialdir=self.path.parent if self.path else release_dir(),
            filetypes=[("热像仪固件", "*.zip *.bin"), ("USB 固件包", "*.zip"), ("BIN 镜像", "*.bin")])
        if file:
            self.load(Path(file))

    def load(self, path):
        if not path or self.job == "write" or self.confirming:
            return
        self.image = None
        self.path = Path(path).absolute()
        name = self.path.name
        face = font.Font(font=self.filename["font"])
        n = min(len(name), 58)
        while face.measure(name) > self.px(417) and n > 10:
            n -= 2
            name = self.path.name[:n//2] + "…" + self.path.name[-n//2:]
        self.filename.configure(text=name)
        try:
            image = self.image = load_image(self.path)
            check = "清单与镜像校验通过" if image.manifest else "镜像内部校验通过"
            self.valid.configure(text="✓  " + check, fg=TEAL)
            self.meta.configure(text=f"v{image.version}    ·    {image.kind}    ·    应用 {len(image.app)/1024:.1f} KiB", fg=MUTED)
            self.log(f"{self.path}\n{check}，应用 SHA-256  {image.digest}")
        except Exception as exc:
            self.valid.configure(text="校验失败", fg=RED)
            self.meta.configure(text="请重新选择项目固件，详见日志", fg=RED)
            self.log(f"{self.path}\n{exc}")
        self.idle()

    def progress(self, text, percent=0, color=INK):
        self.percent = percent
        self.status.configure(text=text, fg=color)
        if percent:
            self.bar.place(x=0, y=0, relheight=1, relwidth=percent / 100)
        else:
            self.bar.place_forget()
        self.bar.configure(bg=RED if color == RED else TEAL)
        self.count.configure(text=f"{percent}%")

    def selected(self, event=None):
        self.ports_box.selection_clear()
        self.idle()

    def idle(self):
        if self.job:
            return
        self.controls()
        if not self.image:
            self.progress("请选择有效的固件文件")
        elif not self.tool:
            self.progress("工具链未就绪，点击刷新重试", color=RED)
        elif self.ports_box.current() < 0:
            self.progress("等待选择设备")
        else:
            self.progress(f"已就绪  ·  将升级到 v{self.image.version}", color=TEAL)

    def controls(self):
        enabled = not self.job and self.image and self.tool and self.ports_box.current() >= 0
        self.start.configure(state="normal" if enabled else "disabled",
                             bg=TEAL if enabled else "#DDE6ED", cursor="hand2" if enabled else "arrow")
        for btn in (self.refresh, self.choose):
            btn.configure(state="disabled" if self.job else "normal", bg="#EAF0F5")
        for box in (self.ports_box, self.baud):
            box.configure(state="disabled" if self.job else "readonly")

    def run(self, action, *args):
        self.job, self.result, self.error = action, None, ""
        self.controls()
        threading.Thread(target=self.runner, args=([action, *args], self.events), daemon=True).start()

    def refresh_ports(self):
        if not self.tool:
            self.run("check")
            return
        self.progress("正在查找屏幕板")
        self.ports_box.configure(values=())
        self.ports_box.set("正在查找…")
        self.ports = []
        self.run("ports")

    def confirm(self):
        i = self.ports_box.current()
        if self.job or i < 0 or not self.image or not self.tool:
            return
        port, serial = self.ports[i]
        baud = self.baud.get()
        digest = self.image.fingerprint
        detail = ("首次迁移将写入引导、分区表和空闲 OTA 槽，保留校准、设置和 SD 卡存档。"
                  if self.image.bootloader else "写入应用并保留校准、设置和 SD 卡存档。")
        self.confirming = True
        try:
            ok = messagebox.askokcancel("确认升级", f"将 v{self.image.version} 写入 {port} 的热像仪？",
                detail=f"{self.path.name}\n{serial or port}  ·  {baud} 波特\n\n{detail}\n设备将重启。",
                parent=self.root, default="cancel")
        finally:
            self.confirming = False
        if ok and self.image and self.image.fingerprint == digest:
            self.log(f"开始升级  {port}  ·  {baud}  ·  v{self.image.version}")
            self.progress("正在重新校验文件")
            self.run("write", port, serial, baud, str(self.path), digest)

    def poll(self):
        while not self.events.empty():
            item = self.events.get_nowait()
            kind = item["event"]
            if kind == "log":
                self.log(item["text"])
            elif kind == "progress":
                if self.status.cget("text") != item["text"]:
                    self.log(item["text"])
                self.progress(item["text"], item["percent"])
            elif kind == "error":
                self.error = item["text"]
                self.log(self.error)
            elif kind == "done":
                self.done(item["code"])
            else:
                self.result = item
        self.poll_id = self.root.after(50, self.poll)

    def done(self, code):
        job, self.job = self.job, None
        expected = {"check": "tool", "ports": "ports", "write": "success"}[job]
        if code or not self.result or self.result["event"] != expected:
            if job == "check":
                self.tool_label.configure(text="工具链不可用", fg=RED)
            if job == "ports":
                self.ports_box.set("查找失败，请重试")
            self.controls()
            failure = {"check": "工具链不可用，请查看日志并刷新", "ports": "查找设备失败，请查看日志",
                       "write": "升级未完成，请查看日志"}[job]
            self.progress(failure, self.percent, RED)
            self.log(failure)
            if job == "write":
                detail = ("请查看日志。如果写入过程被中断，请保持连接并尝试重新升级。"
                          if self.percent >= 18 else "请检查 USB 连接和串口占用。连接不稳定可改用 115200。")
                messagebox.showerror("升级未完成", (self.error or failure)[:450], detail=detail, parent=self.root)
            return
        if job == "check":
            self.tool = self.result["version"]
            self.tool_label.configure(text=f"●  esptool {self.tool}", fg=TEAL)
            self.log(f"PlatformIO  ·  esptool {self.tool}  ·  pyserial {self.result['serial']}")
            self.idle()
        elif job == "ports":
            self.ports = self.result["items"]
            items = [f"{port}   ·   {serial or 'Espressif USB'}" for port, serial in self.ports]
            self.ports_box.configure(values=items)
            self.ports_box.set("请选择屏幕板" if items else "未发现屏幕板")
            if len(items) == 1:
                self.ports_box.current(0)
            self.log(f"发现 {len(items)} 个乐鑫 USB 串口。")
            self.idle()
            if not items:
                self.progress("未发现屏幕板，请检查 USB 数据线后刷新")
        else:
            self.controls()
            self.progress(f"v{self.image.version} 升级完成，应用和设置区已核对", 100, TEAL)
            self.log(self.status.cget("text"))

    def close(self):
        if self.job == "write":
            messagebox.showwarning("升级中", "请保持 USB 连接，等待升级结束后关闭窗口。", parent=self.root)
        else:
            self.root.after_cancel(self.poll_id)
            self.root.destroy()


def main():
    enable_dpi()
    root = tk.Tk()
    testing = sys.argv[1:2] == ["--self-test"]
    if testing:
        root.withdraw()
    args = sys.argv[2:] if testing else sys.argv[1:]
    app = App(root, Path(args[0]) if args else None)
    if testing:
        def check():
            if app.job:
                root.after(50, check)
            else:
                root.quit()
        root.after(50, check)
        root.after(15000, root.quit)
    root.mainloop()
    if testing:
        ok = app.tool and app.image and not app.job and not app.ports and app.start["state"] == "disabled"
        app.close()
        return 0 if ok else 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
