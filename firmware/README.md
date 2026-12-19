# 固件构建与烧录

[项目首页](../README.md) · [接线](../docs/hardware.md) · [USB 升级](烧录说明.md) · [OTA 接入](../docs/services.md) · [开发和测试](../docs/development.md)

本目录对应 v0.22.12。目标为 LCDWiki ES3C28P / ES3N28P V1.0，ESP32-S3、16 MB Flash、8 MB OPI PSRAM。请保留上一级的 `tools/`，构建和 USB 工具通过相对路径调用它。

## 1. 编译公开版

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
| 已装过兼容的本项目固件，需要保留设置 | 先制作 USB 包，再按[升级说明](烧录说明.md)操作 |
| 其他项目、未知分区、旧 v0.1.x、已加密或启用安全启动 | 先查明原固件和分区，保存可恢复的备份。普通升级工具不处理这些情况 |

### 空白板初装

接屏幕板的 USB 数据口，关闭串口监视器。用 `pio device list` 确认端口，把示例中的 `COM7` 换成实际值。第二条命令会写入引导程序、分区表和应用。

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

两个脚本都应正常退出。第一个脚本检查工程、应用版本、分区、镜像摘要及构建模式，输出到 `release/platformio/v0.22.12/`。第二个生成 `release/mlx90642-es3x28p-v0.22.12-usb.zip`，并核验 ZIP 内容。升级时使用完整 ZIP 或分段目录。保留 ZIP 中的许可文件。

空白板不走 USB 迁移工具。已有设备也不要用初装命令代替迁移。旧包和新包同时存在时，请用 `-Package` 指定刚生成的文件。

## 3. 通过 Wi-Fi 更新

可选的 [Release Dispatcher（RD）](https://github.com/SydneyOwl/release-dispatcher) 服务端已经开源。按[部署与接入指南](../docs/services.md)创建项目和设备凭据，首次通过 USB 安装 `configured` 固件。以后只需在 RD 上传新版本的应用 `firmware.bin`。带设备凭据的应用镜像和 USB 包仅供私用。

## 4. 常见问题

- **找不到构建脚本**　请从整个仓库取源码，保留 `firmware/` 与 `tools/` 的同级关系。
- **提示 sdkconfig 过旧**　备份本地修改后移开自动生成的 `sdkconfig.es3x28p`，原生 IDF 用户移开 `sdkconfig`，保留 [sdkconfig.defaults](sdkconfig.defaults) 再构建。
- **包与构建模式不符**　检查 `MLX_RD_CONFIG` 和 `MLX_OTA_OFFLINE_TEST` 是否在当前终端有值。恢复默认模式后要重新编译、打包。见[自建服务](../docs/services.md)。
- **没有图像或画面方向异常**　参阅[探头诊断](../docs/thermal.md)和[横竖安装判断](../enclosure-v2/PROBE.md)。
