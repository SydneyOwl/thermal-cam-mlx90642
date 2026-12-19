"""UI state tests. Replace the worker completely, including device discovery."""
from pathlib import Path
from tempfile import TemporaryDirectory
import time
import tkinter as tk
import unittest
from unittest.mock import patch

from app import App
from fixtures import legacy_zip


class GuiTests(unittest.TestCase):
    def setUp(self):
        self.calls = []
        self.ports = []
        self.root = tk.Tk()
        self.root.withdraw()
        folder = TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.ui = App(self.root, runner=self.fake, initial=legacy_zip(Path(folder.name)))
        self.addCleanup(self.ui.close)
        self.settle()

    def fake(self, args, queue):
        self.calls.append(args)
        if args[0] == "check":
            queue.put(dict(event="tool", version="4.9.0", serial="3.5"))
        elif args[0] == "ports":
            queue.put(dict(event="ports", items=self.ports))
        elif args[0] == "write":
            queue.put(dict(event="progress", percent=84, text="正在回读"))
            queue.put(dict(event="success"))
        queue.put(dict(event="done", code=0))

    def settle(self):
        end = time.monotonic() + 3
        while self.ui.job and time.monotonic() < end:
            self.root.update()
            time.sleep(0.01)
        self.assertIsNone(self.ui.job)

    def test_explicit_refresh_and_selection(self):
        self.assertEqual(self.calls, [["check"]])
        self.assertEqual(self.ui.start["state"], "disabled")
        self.ui.refresh.invoke()
        self.settle()
        self.assertEqual(self.ui.start["state"], "disabled")
        self.ports = [("COM6", "A"), ("COM7", "B")]
        self.ui.refresh.invoke()
        self.settle()
        self.assertEqual(self.ui.ports_box.current(), -1)
        self.ui.ports_box.current(1)
        self.ui.selected()
        self.assertEqual(self.ui.start["state"], "normal")
        self.ui.load(Path(__file__))
        self.assertEqual(self.ui.start["state"], "disabled")
        self.assertIsNone(self.ui.image)

    def test_confirmation_and_progress(self):
        self.ports = [("COM7", "B")]
        self.ui.refresh.invoke()
        self.settle()
        self.assertEqual(self.ui.ports_box.current(), 0)
        with patch("app.messagebox.askokcancel", return_value=False):
            self.ui.start.invoke()
        self.assertEqual(self.calls, [["check"], ["ports"]])
        self.ui.baud.current(1)
        selected = self.ui.path
        fingerprint = self.ui.image.fingerprint
        with patch("app.messagebox.askokcancel", return_value=True):
            self.ui.start.invoke()
        self.assertEqual(self.ui.start["state"], "disabled")
        self.ui.load(Path(__file__))
        self.assertEqual(self.ui.path, selected)
        self.settle()
        self.assertEqual(self.calls[-1], ["write", "COM7", "B", "115200", str(selected), fingerprint])
        self.assertEqual(self.ui.percent, 100)
        self.assertIn("升级完成", self.ui.status["text"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
