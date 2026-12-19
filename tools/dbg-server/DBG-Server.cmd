@echo off
setlocal
set "DBG_PYTHON=%USERPROFILE%\.platformio\penv\Scripts"
set "DBG_CHECK=import ssl, tkinter; raise SystemExit(not getattr(ssl, 'HAS_PSK', False))"
if exist "%DBG_PYTHON%\pythonw.exe" (
    "%DBG_PYTHON%\python.exe" -B -c "%DBG_CHECK%" >nul 2>&1
    if not errorlevel 1 (
        start "" "%DBG_PYTHON%\pythonw.exe" -B "%~dp0dbgserver_gui.py"
        exit /b
    )
)
where pyw.exe >nul 2>&1
if not errorlevel 1 (
    py.exe -3 -B -c "%DBG_CHECK%" >nul 2>&1
    if not errorlevel 1 (
        start "" pyw.exe -3 -B "%~dp0dbgserver_gui.py"
        exit /b
    )
)
echo Python 3.13 or newer with Tk and OpenSSL PSK is required.
pause
