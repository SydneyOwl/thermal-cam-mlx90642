"""Small native Windows integrations for the Tk window."""
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path


def enable_dpi():
    try:
        c.windll.shcore.SetProcessDpiAwareness(1)
    except OSError:
        c.windll.user32.SetProcessDPIAware()


def enable_drop(root, accept):
    """Receive dropped files through WM_DROPFILES without an external Tcl extension."""
    shell, controls = c.windll.shell32, c.windll.comctl32
    proc = c.WINFUNCTYPE(c.c_ssize_t, w.HWND, w.UINT, w.WPARAM, w.LPARAM, c.c_size_t, c.c_size_t)
    controls.SetWindowSubclass.argtypes = [w.HWND, proc, c.c_size_t, c.c_size_t]
    controls.DefSubclassProc.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
    controls.DefSubclassProc.restype = c.c_ssize_t
    shell.DragQueryFileW.argtypes = [w.HANDLE, w.UINT, w.LPWSTR, w.UINT]
    shell.DragFinish.argtypes = [w.HANDLE]
    shell.DragAcceptFiles.argtypes = [w.HWND, w.BOOL]
    c.windll.user32.GetParent.argtypes = [w.HWND]
    c.windll.user32.GetParent.restype = w.HWND

    @proc
    def handle(hwnd, msg, wp, lp, ident, extra):
        if msg != 0x0233:
            return controls.DefSubclassProc(hwnd, msg, wp, lp)
        try:
            if shell.DragQueryFileW(wp, 0xFFFFFFFF, None, 0) == 1:
                size = shell.DragQueryFileW(wp, 0, None, 0) + 1
                buf = c.create_unicode_buffer(size)
                if shell.DragQueryFileW(wp, 0, buf, size):
                    root.after_idle(accept, Path(buf.value))
        finally:
            shell.DragFinish(wp)
        return 0

    root.update_idletasks()
    hwnd = c.windll.user32.GetParent(root.winfo_id())
    if not controls.SetWindowSubclass(hwnd, handle, 1, 0):
        return False
    root.drop_handler = handle  # Keep the callback alive for the window's lifetime.
    shell.DragAcceptFiles(hwnd, True)
    return True
