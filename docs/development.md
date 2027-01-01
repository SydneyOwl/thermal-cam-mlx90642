# 开发和验证

[首页](../README.md) · [固件编译](../firmware/README.md) · [工具](../tools/README.md) · [第三方许可](../THIRD_PARTY.md)

## 代码从哪里读

| 目录或文件 | 职责 |
| --- | --- |
| [main.c](../firmware/src/main.c)、[CMakeLists.txt](../firmware/src/CMakeLists.txt) | 实机启动、任务协调和 ESP-IDF 组件装配 |
| [core_sources.txt](../firmware/src/core_sources.txt) | 实机与 WebAssembly 模拟器共用的 C 模块清单。新增可移植模块时在这里登记 |
| `thermal.c`、`sensor.c`、`mlx_bus.c` | 温度矩阵、采集状态机和 I²C 总线。传感器驱动在 [components](../firmware/components/) |
| `ui.c`、`controls.c`、`screen.c`、`touch.c` | 绘制、触控逻辑和实际显示设备 |
| [media_port.h](../firmware/src/media_port.h) | 存档与工作队列接口，实机由 `media_device.c` 实现，模拟器由 `prototype/media_port.c` 实现 |
| `instrument.c`、`microphone.c`、`spectrum.c` | 切换探头与麦克风、采样和频谱分析 |
| `network_device.c`、`rd_ota.c`、`rd_backup.c` | 网络任务、可选更新与设置备份 |
| `remote_debug.c`、`remote_command.c`、[dbg-server](../tools/dbg-server/README.md) | 设备配对、指令授权和电脑接收端 |
| [prototype](../firmware/prototype/) | 浏览器适配、模拟场景和单文件 HTML 构建 |
| [tests](../firmware/tests/) | 主机 C 测试、设备桩、WebAssembly 交互回归和本地网络测试 |

调试接收端只接受规定的报文字段。修改设备上报内容时，请同步检查接收端的校验规则、界面和 JSONL 输出，避免写入凭据或用户数据。

## 开发环境

已验证的组合为 Windows、PowerShell 7、PlatformIO Core 6.2.0、Espressif32 6.12.0、ESP-IDF 5.5.0、Zig 0.15.2 和 Node.js 24。模拟器脚本使用 Python 3.10+。调试接收端需 Python 3.13+ 且支持 TLS-PSK。

[分区表](../firmware/partitions.csv)保留 20 KiB NVS、8 KiB 启动选择区、4 MiB factory 和两个 4 MiB OTA 槽。默认公开配置同样保留这套布局，供 USB 双槽升级使用。修改分区需同步检查烧录工具与双槽升级测试。

## 重建离线模拟器

仓库附带已生成的 [prototype.html](../firmware/prototype.html)，可下载到本机直接打开。修改共用界面、逻辑或模拟器适配层后在 `firmware/` 执行以下命令，重新生成 HTML 并运行交互回归。

```powershell
python -B prototype/build.py
node tests/prototype.mjs
```

模拟器将 C 代码编译成 WebAssembly，与界面和示例数据一起嵌入 HTML。热源、麦克风信号、存档和网络响应均由程序模拟。电源、总线、屏幕时序和测温表现仍需用实机验证。

## 主机回归

以下命令从 `firmware/` 运行。先编译一次公开版固件以备齐 ESP-IDF 头文件。测试脚本在 `.pio/host/` 建立临时目录，不烧录硬件。FTP 测试只监听本机回环地址，格式化测试使用内存磁盘。

```powershell
pio run -e es3x28p
.\tests\run.ps1
.\tests\ota.ps1
.\tests\backup.ps1
.\tests\format.ps1
.\tests\ftp.ps1
```

| 命令 | 覆盖内容 |
| --- | --- |
| `run.ps1` | 热像测温、触摸、录像、存档恢复、麦克风频谱、休眠唤醒和出厂设置 |
| `ota.ps1`、`backup.ps1` | 签名清单、下载失败、回滚历史、加密封装和模拟 NVS 恢复 |
| `format.ps1`、`ftp.ps1` | FatFs、UTF-8 文件名、断点传输、权限和错误路径 |

从仓库根目录运行配套 Python 测试。以下示例使用默认 PlatformIO Python。图形测试依赖 Tk 和 Windows 桌面环境，使用隐藏窗口及虚拟设备。

```powershell
$py = Join-Path $HOME '.platformio\penv\Scripts\python.exe'
& $py -B -X utf8 -m unittest discover -s tools/firmware-build
& $py -B -X utf8 -m unittest discover -s tools/flasher
& $py -B -X utf8 -m unittest discover -s tools/dbg-server
```

USB 测试用内存合成的双槽镜像验证升级，不需要旧版固件。构建真实 USB 包后可运行 `& $py -B tools/flasher/app.py --self-test`，检查工具链、自动选包和初始禁用状态。

## 在实机复核

- 新板先查设备信息和触摸校准，移动手掌检查热像轴向和四角。试拍 BMP + THM、回放短录像、导出复测 CSV。
- 在「频谱仪」切换频段和瀑布图，暂停后恢复采样。返回主页，打开热像仪并确认画面刷新。
- 已有设备升级前备份数据。验证自检、设置和 SD 文件是否保留。修改供电或装配后另测温升、干涉、供电压降和实际使用时的测温漂移。
- 分发前检查公开模式、应用版本、USB 校验清单和许可证。不要提交 `.pio/`、`managed_components/`、`release/`、设备备份、诊断文件或私有配置。
