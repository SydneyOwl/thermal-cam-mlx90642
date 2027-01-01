# 热像仪固件升级工具

[English](README.en.md)

适用于运行本项目兼容固件的 ES3C28P / ES3N28P。请使用完整的双槽 USB ZIP。

## 使用

1. 在本目录运行 `python app.py`，或按下方步骤构建后打开 `dist/MLX-Flasher.exe`。在项目内启动时会按版本选中最新的本地发布包。也可以拖入项目的 USB ZIP。
2. 停止录像并关闭串口监视器。用 USB 数据线连接**屏幕板**，点击「刷新」。列表显示乐鑫原生 USB 串口（303A:1001）。有多台设备时，按串口和序列号选择。
3. 点击「开始升级」并核对确认。保持连接到回读完成和设备重启。连接不稳定时可以选择 115200。

也可在仓库的 `firmware/` 目录运行 `.\flash.ps1 -Port COM7 -Package "下载的 ZIP 路径"`。详见[保留数据升级](../../firmware/README.md#usb-升级)。

## 写入和验证

- 升级前核对设备标识、ESP32-S3、16 MB Flash、安全状态、现有分区及项目应用。ZIP 会检查版本、文件清单、SHA-256 和应用镜像。空白板和加密设备使用各自的初始化流程。
- 工具只写入非活动 OTA 槽和启动选择区，保留引导程序、分区表、出厂应用与原运行应用。
- 工具按设备和升级包保存备份。升级时会回读核对 `0x9000–0xDFFF` 的 NVS 与原应用。SD 卡存档留在卡上。备份在 `%LOCALAPPDATA%\MLX-Flasher\backups`，包含原设置及应用，请保存在本机。
- 如果 USB 断开，用同一包重试。工具按设备 MAC 和包摘要核对备份，验证保护区域后再继续写入。成功表示回读通过并请求重启，设备上的启动自检结果需在屏幕确认。

## 依赖与构建

界面为 Python / Tkinter，使用 PyInstaller 打包为单个 Windows EXE。运行时继续使用本机 PlatformIO 的 Python、pyserial 与 esptool 4.9.x。默认从 `%USERPROFILE%\.platformio` 查找，也支持 `PLATFORMIO_CORE_DIR`。无需启动 VS Code。移动 EXE 后如未自动找到发布包，直接选择文件即可。

在本目录用 PowerShell 执行以下命令可打包。构建环境与 PlatformIO 环境隔离。

```powershell
$pio = "$HOME\.platformio\penv\Scripts\python.exe"
& $pio -m venv .venv
& .\.venv\Scripts\python.exe -m pip install pyinstaller==6.22.3
& .\.venv\Scripts\python.exe build.py
```

单元测试在临时目录用合成镜像与内存模拟板检查分段包、双槽升级、断点恢复和界面逻辑，不需要旧版发布包，也不枚举或打开串口。可选 EXE 自检还需事先构建[公开 USB 包](../../firmware/README.md)。

```powershell
& $pio -B -X utf8 -m unittest discover -s . -v
$test = Start-Process .\dist\MLX-Flasher.exe -ArgumentList '--self-test' -WindowStyle Hidden -PassThru -Wait
$test.ExitCode  # 0 表示界面、默认包、工具链和初始禁用状态均通过
```
