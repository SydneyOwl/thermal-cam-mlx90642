# Thermal camera firmware upgrade tool

[简体中文](README.md) · [USB upgrade guide](../../firmware/README.en.md#usb-upgrade)

For ES3C28P and ES3N28P boards already running this project's compatible firmware, use the intact dual-slot USB ZIP.

## Using the tool

1. Run `python app.py` here or build and launch `dist/MLX-Flasher.exe` as described below. When launched in the repository, the tool selects the highest local release version. You can drag a USB ZIP into the window. Check the version and language before proceeding.
2. Stop recording, close serial monitors and connect the **display board** with a USB data cable. Click **刷新** (Refresh). The list shows Espressif native USB serial ports (303A:1001). If several devices are connected, select by port and serial number.
3. Click **开始升级** (Start upgrade) and review the confirmation. Keep USB connected until readback and restart finish. Try 115200 baud if the link is unstable.

Alternatively, open PowerShell in the repository's `firmware/` directory and run `.\flash.ps1 -Port COM7 -Package "path-to-downloaded.zip"`. Replace COM7 and the file path. See [preserving settings during upgrades](../../firmware/README.en.md#usb-upgrade).

## Writing and verification

- The tool checks device identity, ESP32-S3, 16 MB flash, security state, partition table and installed application. It verifies the ZIP version, file list, SHA-256 digests and application image. Blank and encrypted boards require their own setup procedures.
- Only the inactive OTA slot and boot selection area are written. The bootloader, partition table, factory app and previously running app are preserved.
- Backups are organized by device and package. The tool reads back the NVS region at `0x9000–0xDFFF` and the original application for comparison. SD files remain on the card. Keep backups under `%LOCALAPPDATA%\MLX-Flasher\backups` private because they contain settings and application data.
- If USB disconnects, retry with the same package. The tool matches the backup to the device MAC and package digest and verifies protected regions before resuming. Success means readback passed and a restart was requested. Check the boot self-test on the device.

## Dependencies and build

The Python/Tkinter GUI is packaged as a single Windows EXE with PyInstaller. At runtime it still uses the local PlatformIO Python, pyserial and esptool 4.9.x. The default root is `%USERPROFILE%\.platformio`. `PLATFORMIO_CORE_DIR` is also supported. VS Code can stay closed. If the moved EXE cannot find the package, select the file manually.

Run the following in PowerShell from this folder. The packaging environment is isolated from the PlatformIO environment.

```powershell
$pio = "$HOME\.platformio\penv\Scripts\python.exe"
& $pio -m venv .venv
& .\.venv\Scripts\python.exe -m pip install pyinstaller==6.22.3
& .\.venv\Scripts\python.exe build.py
```

Unit tests use synthetic images in temporary folders and a simulated board in memory to check split packages, dual-slot upgrades, interrupted transfers and the GUI. They require no previous release and do not enumerate or open serial ports. The optional EXE self-test requires a [local public ZIP](../../firmware/README.en.md) first.

```powershell
& $pio -B -X utf8 -m unittest discover -s . -v
$test = Start-Process .\dist\MLX-Flasher.exe -ArgumentList '--self-test' -WindowStyle Hidden -PassThru -Wait
$test.ExitCode  # 0 means the GUI, default package, toolchain and initial disabled state passed
```
