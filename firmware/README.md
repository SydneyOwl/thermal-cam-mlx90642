# 固件构建与烧录

[English](README.en.md)

[项目首页](../README.md) · [接线](../docs/hardware.md) · [USB 升级](#usb-升级) · [OTA 接入](../docs/services.md) · [开发和测试](../docs/development.md)

目标为 LCDWiki ES3C28P / ES3N28P V1.0，ESP32-S3、16 MB Flash、8 MB OPI PSRAM。请保留上一级的 `tools/`，构建和 USB 工具通过相对路径调用它。

## 1. 编译公开版

本地构建默认读取当前提交上的版本标签。没有标签或使用源码压缩包时，采用 [CHANGELOG](../CHANGELOG.md) 中首个带版本号的二级标题。可在构建前设置 `$env:MLX_VERSION = '1.2.3'` 指定版本，并保留到打包结束。用 `$env:MLX_VERSION = $null` 恢复自动选择。

安装 [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html) 或打开带 PlatformIO 的终端。下面以 Windows、PowerShell 7 和默认的 PlatformIO 安装目录为例。所有命令均在 `firmware/` 内执行。

```powershell
pio --version
$env:MLX_RD_CONFIG = $null
$env:MLX_OTA_OFFLINE_TEST = $null
pio run -e es3x28p
if ($LASTEXITCODE) { throw '固件构建失败' }
Get-Content .pio/build/es3x28p/rd_build_mode.txt
```

[platformio.ini](platformio.ini) 固定 `espressif32@6.12.0`。本版使用 ESP-IDF 5.5.0。首次构建需要下载框架和工具链。热像驱动和字库随仓库提供，许可见[第三方说明](../THIRD_PARTY.md)。请勿提交自动生成的 `sdkconfig.es3x28p` 或 `.pio/`。

上面的命令在当前终端取消 RD 和离线测试模式，不会删除配置文件。**公开打包前，请确认最后一行是 `public`。** 各模式共用 `.pio/build/es3x28p/firmware.bin` 这个路径。`configured` 镜像内含设备凭据，不可公开分享。

`firmware.bin` 仅含应用，不含完整引导程序和分区表。不要把它写到 0x0。

## 2. 选择写入方式

| 设备状态 | 做法 |
| --- | --- |
| 确认空白的开发板 | 用下面的 PlatformIO 初装命令 |
| 已装过兼容的本项目固件，需要保留设置 | 先制作 USB 包，再按[升级说明](#usb-升级)操作 |
| 其他项目、未知分区、已加密或启用安全启动 | 先查明原固件和分区，保存可恢复的备份。普通升级工具不处理这些情况 |

### 空白板初装

下载预编译包可直接按[首页的分段地址和命令](../README.md#固件下载与使用)初装。自行编译时，接屏幕板的 USB 数据口，关闭串口监视器。用 `pio device list` 确认端口，把示例中的 `COM7` 换成实际值。第二条命令会写入引导程序、分区表和应用。

```powershell
pio device list
pio run -e es3x28p -t upload --upload-port COM7
```

初装后触摸版显示主页。进入「系统设置 → 系统维护 → 设备信息」核对版本，再进入热像仪检查探头和帧率。无触摸版直达热像。默认关闭应用串口日志，不能仅凭终端没有输出判断烧录失败。

### 制作 USB 升级包

```powershell
$pioRoot = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
$py = Join-Path $pioRoot 'penv\Scripts\python.exe'
& $py -B -X utf8 ../tools/firmware-build/package.py --platformio
if ($LASTEXITCODE) { throw '分段打包失败' }
& $py -B -X utf8 ../tools/firmware-build/deliver.py
if ($LASTEXITCODE) { throw 'USB 打包失败' }
```

两个脚本都应正常退出。第一个脚本检查工程、应用版本、分区、镜像摘要及构建模式，输出到 `release/platformio/vX.Y.Z/`。第二个生成 `release/mlx90642-es3x28p-vX.Y.Z-usb.zip`，并核验 ZIP 内容。升级时使用完整 ZIP 或 `package.py` 生成的分段目录。直接解压的目录不含分段校验清单，不能替代原始 ZIP。ZIP 内仅有三个 BIN，文件摘要和许可声明保存在 ZIP 注释中。请保留原始 ZIP。

空白板不走 USB 升级工具。已有设备也不要用初装命令代替升级。旧包和新包同时存在时，请用 `-Package` 指定刚生成的文件。

## 双语发布

中文默认环境是 `es3x28p`。英文编译和空白板初装均将 `-e es3x28p` 改为 `-e es3x28p-en`。两种语言各自使用独立的构建目录和 sdkconfig。英文版在上文同一 PowerShell 会话中这样打包：

```powershell
pio run -e es3x28p-en
if ($LASTEXITCODE) { throw '英文编译失败' }
& $py -B -X utf8 ../tools/firmware-build/package.py --platformio --english
if ($LASTEXITCODE) { throw '英文分段打包失败' }
& $py -B -X utf8 ../tools/firmware-build/deliver.py --english
if ($LASTEXITCODE) { throw '英文 USB 打包失败' }
```

英文包在 `release/en/`，文件名以 `-en-usb.zip` 结尾。升级时从本目录运行仓库内的脚本，显式指定 `-Package`。源码目录的默认升级命令仍选择中文包。

在 GitHub Actions 手动运行 [Bilingual firmware](../.github/workflows/firmware.yml) 时填写 `X.Y.Z`，只生成两个测试包。正式发布直接推送 `vX.Y.Z` 标签，CI 去掉前缀 `v`，通过 `MLX_VERSION` 将版本注入编译和打包步骤。每段为 0–999 的整数，不加前导零。两个公开版均通过校验后，工作流会创建一个 GitHub Release，附带 `-zh-usb.zip`、`-en-usb.zip`，两个 ZIP 的 SHA-256 列在发布说明中。本地中文包沿用原文件名。

## USB 升级

适用于已经运行本项目兼容固件的 LCDWiki ES3C28P / ES3N28P V1.0。请使用完整分段 USB ZIP。工具会检查 ESP32-S3、16 MB Flash、设备标识、安全状态、已有分区和应用。**不要将 ZIP 内的应用 BIN 直接写到 0x0。**

空白板请按[初装步骤](#空白板初装)操作。未知分区、启用安全启动或加密的设备请先核实原方案并做好备份。

### 准备

1. 使用 Windows、PowerShell 和安装了本项目平台包的 PlatformIO。串口工具依赖平台包中的 esptool 4.9.x 与 pyserial。脚本从 `%USERPROFILE%\.platformio` 或 `PLATFORMIO_CORE_DIR` 查找它们。
2. 确认固件来自可信来源。用 `Get-FileHash .\文件名.zip` 核对发布说明中的 SHA-256。仅使用原始 ZIP。离线测试包不能写入设备。含自建服务凭据的包仅供本人使用。
3. 结束录像，备份重要文件。可从「系统设置 → 存储管理」安全弹出 SD 卡。关闭串口监视器，接屏幕板的 USB 数据口。
4. 下载对应版本的完整源码，在 `firmware/` 目录打开 PowerShell，修改包路径、版本号、语言和端口。ZIP 不含脚本，无需解压。

### 写入

先预览端口与包路径。`-WhatIf` 不连设备、不执行镜像验证。核对无误后再执行最后一行，保持供电。

```powershell
$zip = "C:\Downloads\mlx90642-es3x28p-vX.Y.Z-zh-usb.zip"
pio device list
.\flash.ps1 -Port COM7 -Package $zip -WhatIf
.\flash.ps1 -Port COM7 -Package $zip
```

连接不稳定可加 `-Baud 115200`。如脚本拒绝当前设备或镜像，请先排查原因，勿跳过检查。校验失败时换用完整且未改动的同一版本包。

### 升级与恢复

- 现有双槽设备写入非活动槽，先核对原应用和设置，再更新启动选择。工具在 `%LOCALAPPDATA%\MLX-Flasher\backups` 按设备保存本地备份。备份含原应用和设置，可能包含联网凭据，请勿上传或分享。
- USB 中断后，连接同一块板并用同一个包重试。保留本地备份。若备份、分区或设备身份校验失败，请先查明原因，避免整片擦除。

成功提示说明写入和回读检查完成。等待设备重启并完成自检。在「系统设置 → 系统维护 → 设备信息」核对版本，再检查校准、屏幕旋转、联网和存档。升级不要求格式化 SD 卡。

公开版保留 USB 双槽和启动回滚，默认没有线上更新或云备份服务。此前安装的版本如果使用私人服务，换成公开版后将无法通过原服务在线升级或恢复备份。

## 3. 通过 Wi-Fi 更新

可选的 [Release Dispatcher（RD）](https://github.com/SydneyOwl/release-dispatcher) 服务端已经开源。按[部署与接入指南](../docs/services.md)创建项目和设备凭据，首次通过 USB 安装 `configured` 固件。以后只需在 RD 上传新版本的应用 `firmware.bin`。带设备凭据的应用镜像和 USB 包仅供私用。

## 4. 常见问题

- **找不到构建脚本**　请从整个仓库取源码，保留 `firmware/` 与 `tools/` 的同级关系。
- **提示 sdkconfig 过旧**　备份本地修改后移开自动生成的 `sdkconfig.es3x28p`，原生 IDF 用户移开 `sdkconfig`，保留 [sdkconfig.defaults](sdkconfig.defaults) 再构建。
- **包与构建模式不符**　检查 `MLX_RD_CONFIG` 和 `MLX_OTA_OFFLINE_TEST` 是否在当前终端有值。恢复默认模式后要重新编译、打包。见[自建服务](../docs/services.md)。
- **没有图像或画面方向异常**　参阅[探头诊断](../docs/thermal.md)和[横竖安装判断](../enclosure-v2/PROBE.md)。
