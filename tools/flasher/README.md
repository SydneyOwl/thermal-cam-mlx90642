# 热像仪固件升级工具

适用于运行本项目兼容固件的 ES3C28P / ES3N28P。v0.5.0 起使用新的分段 USB ZIP，支持旧版首次迁移和后续有线更新。

## 使用

1. 在本目录运行 `python app.py`，或按下方步骤构建后打开 `dist/MLX-Flasher.exe`。在项目内启动时会按版本选中最新的本地发布包。也可以拖入项目的 USB ZIP。
2. 停止录像并关闭串口监视器。用 USB 数据线连接**屏幕板**，点击「刷新」。列表显示乐鑫原生 USB 串口（303A:1001）。有多台设备时，按串口和序列号选择。
3. 点击「开始升级」并核对确认。保持连接到回读完成和设备重启。连接不稳定时可以选择 115200。

也可在 USB 包解压目录运行 `.\flash.ps1 -Port COM7`。用于保留数据的详细步骤见[烧录说明](../../firmware/烧录说明.md)。

## 写入和验证

- 升级前核对设备标识、ESP32-S3、16 MB Flash、安全状态、现有分区及项目应用。ZIP 会检查版本、文件清单、SHA-256 和应用镜像。空白板和加密设备使用各自的初始化流程。
- v0.5.0 第一次 USB 迁移保留旧 factory 应用，把新应用写到 `ota_0`。引导和分区表分开写，启动选择最后更新。后续有线更新写另一槽并保留前一个应用和其启动选择。
- 工具按设备和升级包保存备份。首次迁移和后续有线更新均会回读核对 `0x9000–0xDFFF` 的 NVS 与原应用。SD 卡存档留在卡上。备份在 `%LOCALAPPDATA%\MLX-Flasher\backups`，包含原设置及应用，请保存在本机。
- 如果 USB 断开，用同一包重试。工具按设备 MAC 和包摘要核对备份，验证保护区域后再继续写入。成功表示回读通过并请求重启，设备上的启动自检结果需在屏幕确认。
- 早于 v0.5.0 的旧版应用包继续用于原单 factory 分区。旧版全镜像输入仅按原有工具逻辑提取应用。

## 依赖与构建

界面为 Python / Tkinter，使用 PyInstaller 打包为单个 Windows EXE。运行时继续使用本机 PlatformIO 的 Python、pyserial 与 esptool 4.9.x。默认从 `%USERPROFILE%\.platformio` 查找，也支持 `PLATFORMIO_CORE_DIR`。无需启动 VS Code。移动 EXE 后如未自动找到发布包，直接选择文件即可。

在本目录用 PowerShell 执行以下命令可打包。构建环境与 PlatformIO 环境隔离。

```powershell
$pio = "$HOME\.platformio\penv\Scripts\python.exe"
& $pio -m venv .venv
& .\.venv\Scripts\python.exe -m pip install pyinstaller==6.22.3
& .\.venv\Scripts\python.exe build.py
```

单元测试在临时目录用合成镜像与内存模拟板检查旧格式、迁移、断点恢复和界面逻辑，不需要旧版发布包，也不枚举或打开串口。可选 EXE 自检还需事先构建[公开 USB 包](../../firmware/README.md)。

```powershell
& $pio -B -X utf8 -m unittest discover -s . -v
$test = Start-Process .\dist\MLX-Flasher.exe -ArgumentList '--self-test' -WindowStyle Hidden -PassThru -Wait
$test.ExitCode  # 0 表示界面、默认包、工具链和初始禁用状态均通过
```
