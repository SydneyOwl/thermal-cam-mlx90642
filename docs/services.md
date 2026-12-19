# 用 Release Dispatcher 给热像仪做 OTA 更新

[项目首页](../README.md) · [RD 开源仓库](https://github.com/SydneyOwl/release-dispatcher) · [RD 中文指南](https://github.com/SydneyOwl/release-dispatcher/blob/master/README_CN.md) · [USB 升级](../firmware/烧录说明.md)

[Release Dispatcher（RD）](https://github.com/SydneyOwl/release-dispatcher) 是我们另一个开源项目。你可以在自己的服务器上运行它，通过网页发布应用固件、管理设备备份。热像仪通过 Wi-Fi 获取并验证签名清单，将新固件写入备用槽。镜像通过校验后才会切换启动槽。

**公开版默认关闭 OTA 和云备份。** 只想用 USB 升级，可以直接看[烧录说明](../firmware/烧录说明.md)。想试 OTA，准备一台能运行 Docker Compose 的服务器、一个设备能访问的 HTTPS 域名，以及一台有触摸屏的热像仪。首次用 USB 写入带自己服务配置的固件，之后再从设备检查更新。

下面用一台设备从 `v0.22.12` 升到 `v0.22.13` 举例。后者只是演示用的版本号。所有屏幕截图来自[开源版离线模拟器](../firmware/prototype.html)，网络和安装进度都是模拟的。

[部署 RD](#部署-rd) · [新建项目](#新建项目) · [首次接入](#首次接入) · [发布下一版](#发布下一版) · [云备份](#云备份与还原) · [排错](#常见问题) · [接口](#设备端接口)

## 部署 RD

已经运行 RD 的用户可以直接[新建项目](#新建项目)。以下命令在**服务器**上执行，使用独立的 RD 目录。初次安装时获取源码和 [Compose 文件](https://github.com/SydneyOwl/release-dispatcher/blob/master/compose.yml)。

```sh
git clone https://github.com/SydneyOwl/release-dispatcher.git
cd release-dispatcher
cp .env.example .env
```

1. 编辑 **RD 目录**里的 `.env`，设置 `UPDATE_ORIGIN=https://updates.example.org`。将示例域名换成自己的小写域名，省略默认端口，不带路径或末尾斜杠。
2. 在同一台主机上将这个域名的 HTTPS 请求反向代理到 `http://127.0.0.1:8088`。保留请求路径、`Origin` 和 `Authorization`，为设备提供完整、受信任的证书链。RD 默认只监听主机回环地址。上传限制、代理设置和数据卷备份见 [RD 部署说明](https://github.com/SydneyOwl/release-dispatcher/blob/master/README_CN.md#部署)。
3. 启动服务并获取第一次登录使用的初始化码。如需从源码构建容器，把第一行换成 `docker compose up -d --build`。

```sh
docker compose up -d
docker compose logs dispatcher
```

打开自己的 HTTPS 地址，使用日志里最新的 `Administrator setup code` 创建管理员。初始化码有效期 10 分钟，过期可以在首次设置前执行 `docker compose restart dispatcher` 再看日志。请勿公开日志或初始化码。

**验证部署**　在设备将连接的网络里，用浏览器打开 `https://updates.example.org/healthz`（替换为自己的域名），确认返回 HTTP 200 和 `{"ok":true}`，且没有证书警告。健康检查只验证入口，设备凭据和固件签名还需在后续步骤验证。

## 新建项目

登录 RD 后点击「新建项目」，按下表填写。项目名称可以自定，标识和目标需要与[固件常量](../firmware/src/rd_manifest.h)一致。后台布局可参考 [RD 界面截图](https://github.com/SydneyOwl/release-dispatcher/blob/master/README_CN.md#界面截图)。

| 后台字段 | 本项目的值 |
| --- | --- |
| 项目标识 | `thermal-imager-esp32` |
| 平台、芯片型号 | `ESP32`、`ESP32-S3`，对应清单目标 `esp32-s3` |
| 内置产物校验 | 建议开启，上传时检查 ESP32-S3 应用镜像 |

打开项目的「签名公钥」。首次使用时生成签名密钥对，已有密钥对就沿用当前公钥。复制**原始公钥（Base64）**。再到「客户端」为这台热像仪签发 **Client Key**，它只在创建时显示一次。

| 设备配置字段 | 从哪里取得 | 格式 |
| --- | --- | --- |
| `RD_BASE_URL` | 对外使用的 `UPDATE_ORIGIN` | HTTPS 根地址，不加 `/api` 或项目路径 |
| `CLIENT_KEY` | 「客户端」签发的 Client Key | 43 位字母、数字、下划线或连字符，不加 `Bearer` 前缀 |
| `PUBKEY` | 「签名公钥 → 原始公钥（Base64）」 | 32 字节 Ed25519 原始公钥的标准 Base64，勿填指纹或 PEM |

网页手动发布无需 CI 上传密钥。管理员密码、上传密钥和签名私钥都不应写入设备配置。服务端用私钥签名，已安装的固件用编译时嵌入的公钥验签。更换签名密钥前要为旧设备准备 USB 迁移方案。

## 首次接入

### 在开发电脑上创建配置

在两个仓库以外新建 UTF-8 文件，例如 Windows 用户主目录下的 `mlx-private\device.env`。将下面三项换成实际值。这个文件只供热像仪构建使用，与服务器的 `.env` 分开保存。

```dotenv
RD_BASE_URL=https://updates.example.org
CLIENT_KEY=<客户端创建时显示的设备凭据>
PUBKEY=<原始公钥的标准 Base64>
```

### 构建并检查模式

按[固件构建指南](../firmware/README.md)准备 PlatformIO。在热像仪项目的 `firmware/` 目录打开 PowerShell 7，后续命令在同一终端执行。

```powershell
$ErrorActionPreference = 'Stop'
$pioRoot = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
$py = Join-Path $pioRoot 'penv\Scripts\python.exe'
$env:MLX_OTA_OFFLINE_TEST = $null
$env:MLX_RD_CONFIG = (Resolve-Path -LiteralPath "$HOME\mlx-private\device.env").Path
pio run -e es3x28p
if ($LASTEXITCODE) { throw '固件构建失败' }
Get-Content .pio/build/es3x28p/rd_build_mode.txt
```

确认最后一行显示 `configured` 后再继续。构建脚本只读取 `MLX_RD_CONFIG` 指定的绝对路径，不会自动查找配置。显示 `public` 或 `offline-test` 时请先看[模式说明](#切回公开构建)。

**应用 BIN 本身就包含 Client Key。** 生成的配置头、构建目录、应用镜像和 USB 包都要保密。请勿上传到公开仓库、公开 Release、CI 日志或 RD 分享链接。

### 用 USB 完成首次安装

- **空白板**　在保留上述配置的终端按[空白板初装](../firmware/README.md#空白板初装)写入引导程序、分区表和应用。
- **已经运行本项目兼容固件的板子**　运行下列命令生成私用 USB 包，并预览所选文件和端口。示例假设当前编译的是 `v0.22.12`，请按实际版本和端口修改。

```powershell
& $py -B -X utf8 ../tools/firmware-build/package.py --platformio --configured
if ($LASTEXITCODE) { throw '分段打包失败' }
& $py -B -X utf8 ../tools/firmware-build/deliver.py --configured
if ($LASTEXITCODE) { throw 'USB 打包失败' }
$zip = (Resolve-Path -LiteralPath '.\release\private\mlx90642-es3x28p-v0.22.12-usb.zip').Path
.\flash.ps1 -Port COM7 -Package $zip -WhatIf
```

`-WhatIf` 只预览参数。按[USB 升级说明](../firmware/烧录说明.md)确认现有分区兼容、已备份并核对端口，再去掉 `-WhatIf` 执行。请保留 `-Package $zip`，避免选中同版本的公开包。

重启后，进入「系统设置 → 联网与更新 → Wi-Fi 设置」连上网络，返回点「检查更新」。如果项目中还没有在架版本，设备应显示「已是最新版本」。这一步可以先确认设备能访问 RD，再准备第一次 OTA。

## 发布下一版

### 编译与上传

1. 在自己的开发副本中修改 [firmware/CMakeLists.txt](../firmware/CMakeLists.txt) 的 `set(PROJECT_VER "0.22.12")`，把版本改为 `0.22.13`。固件版本不带 `v`，RD 的 Tag 带 `v`。
2. 保留首次接入时的 `MLX_RD_CONFIG`，重新执行[构建命令](#构建并检查模式)，核对进程成功退出、模式为 `configured`。重新打开终端时要再次设置变量。**后续 OTA 版本也要保留设备配置**，否则设备装上公开版后，下次需要通过 USB 重新接入。
3. 在 RD 中选中该项目，进入「版本发布」，新建草稿。填入 `v0.22.13` 和版本说明，后台自动计算构建号 `22013`。
4. 上传 `firmware/.pio/build/es3x28p/firmware.bin`。检查草稿中的文件大小、SHA-256 和校验结果，核对无误后确认发布。只保存草稿时，设备看不到新版本。

| 用途 | 应选择的文件 |
| --- | --- |
| RD 网页发布 | 本次 `configured` 构建的应用 `firmware.bin`，不超过 4 MiB |
| 已有设备首次接入或 USB 恢复 | `firmware/release/private/` 下的完整 `-usb.zip` |
| 不可用于本项目的 OTA | 引导程序、分区表、整片合并镜像、USB 压缩包 |

在 `firmware/` 目录中执行 `Get-FileHash .pio/build/es3x28p/firmware.bin -Algorithm SHA256` 可核对上传文件。RD 的镜像校验无法代替版本核对。设备还会检查应用工程名 `mlx90642_es3x28p`、镜像版本和清单 Tag 是否一致。

### 在热像仪上安装

| 连接 Wi-Fi 后点「检查更新」 | 确认目标版本后点「继续安装」 | 接好电源，再点「确认安装」 |
| :---: | :---: | :---: |
| ![开源版模拟器的联网与更新页，Wi-Fi 已连接](images/ota-settings.png) | ![开源版模拟器提示从 v0.22.12 升到 v0.22.13](images/ota-available.png) | ![开源版模拟器提示保留校准、设备设置和 SD 卡存档](images/ota-confirm.png) |

**从下载开始到重启完成，请保持供电。** 通常设备先将完整镜像下载到 PSRAM，校验后再显示写入进度。如果无法为整包分配连续内存，设备会边下载边写入备用槽，随后校验，不会单独显示「正在写入」。

重启自检完成后，打开「系统设置 → 系统维护 → 设备信息」，确认版本已更新到示例中的 `v0.22.13`。再次检查更新，应显示「已是最新版本」。

<details>
<summary>查看下载与写入进度</summary>

| 下载阶段可以取消 | 写入阶段保持供电 |
| :---: | :---: |
| ![开源版模拟器下载应用镜像，底部可以取消下载](images/ota-download.png) | ![开源版模拟器显示正在写入和保持供电提示](images/ota-write.png) |

</details>

### 多台设备怎么区分

这份教程按一台设备配置。RD 同一项目的客户端会拿到同一份在架镜像，镜像内含构建时写入的 Client Key。给多台设备分别签发 Key 后，向它们推送同一个 BIN 会把凭据换成同一个。需要隔离时，请按设备建立独立项目，分别调整 [`RD_PROJECT`](../firmware/src/rd_manifest.h) 并独立构建和发布。更改项目或凭据前先处理旧备份。

## 云备份与还原

RD 的备份开关与 OTA 分开，默认关闭。需要时在 RD 项目中打开「设备备份 → 备份设置」，启用备份并设置保留份数。只使用 OTA 可以跳过这一节。

1. 设备联网后进入「系统设置 → 联网与更新 → 备份」，确认备份。成功后可在 RD 的「设备备份」里核对记录。检查更新和安装 OTA 不会自动备份。
2. 需要还原时，在同一台设备上选择「还原」。设备从当前 Client Key 的备份中查找本机记录，下载后校验。还原会覆盖当前设置并重启，开始前请确认，写入时保持供电。

**备份包含 20 KiB 的完整 NVS 设置区。** 其中有 Wi-Fi 密码、调试地址、校准、探头原档和升级历史，也可能含尚未擦除的旧数据。设备上传前会用 AES-256-GCM 加密。RD 仍可看到文件名、版本、大小和摘要等元数据。备份不包含 SD 卡存档和应用固件。

设备端密钥派生依赖 Client Key、项目标识和主板标识。更换主板或项目可能导致旧备份无法解密。新 Client Key 无法读取旧 Key 下的备份。较新固件创建的备份也会被旧固件拒绝。详见 [RD 设备备份与恢复说明](https://github.com/SydneyOwl/release-dispatcher/blob/master/README_CN.md#设备备份与恢复)。

## 常见问题

| 设备提示或现象 | 先检查什么 |
| --- | --- |
| 未配置更新密钥、未配置备份服务 | 核对 `rd_build_mode.txt` 和实际写入的 USB 包，确认是 `configured`。连接 Wi-Fi 不会改变构建模式 |
| 无法同步时间、证书校验失败 | 检查设备网络能否访问 `pool.ntp.org`，确认域名和证书链正确，使用设备内置证书包信任的 HTTPS 证书 |
| 更新服务拒绝访问、设备密钥无效 | 检查项目标识、Client Key 是否属于该项目且有效，代理是否转发 `Authorization` |
| 已是最新版本 | 确认版本已发布、仍在架且构建号高于设备当前版本。没有在架版本时也会显示此提示 |
| 签名或镜像校验失败 | 检查签名公钥、项目标识、芯片、版本和上传文件。确认代理未把下载请求重定向到登录页 |
| 此版本自检失败，已跳过 | 排查导致回退的问题，修复后提高版本号再发布 |
| 服务器未启用备份、没有本机备份 | 检查 RD 备份开关、当前 Client Key 和主板是否与原备份一致 |

## 切回公开构建

在热像仪项目的 `firmware/` 目录清除当前终端里的模式选择，重新构建。

```powershell
$env:MLX_RD_CONFIG = $null
$env:MLX_OTA_OFFLINE_TEST = $null
pio run -e es3x28p
if ($LASTEXITCODE) { throw '固件构建失败' }
Get-Content .pio/build/es3x28p/rd_build_mode.txt
```

确认输出模式为 `public`，再按[公开版打包说明](../firmware/README.md)重新生成两个阶段的产物。切换模式不会清理以前的私有输出。不要直接分享开发目录。

| 模式 | 选择方式 | 打包参数 | 输出和用途 |
| --- | --- | --- | --- |
| `public` | 两个变量均未设 | 无附加参数 | `release/`，本地 USB 可用 |
| `configured` | 显式指定 `MLX_RD_CONFIG` | 两步均加 `--configured` | `release/private/`，只供自己的设备使用 |
| `offline-test` | `MLX_OTA_OFFLINE_TEST=1`，优先于私有配置 | 两步均加 `--offline-test` | `.pio/host/ota-test-release/`，只用于测试，升级工具拒绝写入 |

## 设备端接口

本项目使用 RD 的**签名清单**路径，先请求 `/latest`，再按构建号下载。RD 通用 Arduino 示例里的 `/ota?current_build=…` 直连接口在这里用不到。反向代理应原样转发响应，保留文件长度和备份校验头。

固件把 `/api/v1/projects/thermal-imager-esp32` 拼到服务根地址后，请求使用 HTTPS 和设备 Bearer 认证，不跟随重定向。以下是相对路径。兼容实现可对照[清单解析](../firmware/src/rd_manifest.c)、[更新流程](../firmware/src/rd_ota.c)和[备份流程](../firmware/src/rd_backup.c)。

| 请求 | 服务端响应 |
| --- | --- |
| `GET /latest` | 无更新可返回 204。200 响应是含 `manifest` 和 `signature` 的 JSON，两者均使用 Base64。Ed25519 签名覆盖解码后的清单原始字节 |
| `GET /releases/{build}/artifact` | 返回该构建的应用 BIN。长度、SHA-256、工程名、版本均须和清单匹配。最大 4 MiB |
| `POST /backups` | 接收密文二进制体。读取 `X-Software-Version`、`X-Config-Version`、`X-Backup-Filename`、`X-SHA256`。新增返回 201，重复返回 200，回执含 `duplicate` 和记录字段 |
| `GET /backups` | 返回含 `items` 数组的 JSON。设备取第一条本机文件名匹配的记录，服务端应按从新到旧排序 |
| `GET /backups/{id}/download` | 返回原密文、确切长度以及匹配的 `X-Backup-ID`、`X-SHA256` 头 |

清单使用 `schema=1`、`project=thermal-imager-esp32`、`target=esp32-s3`，字段还包括 `tag`、`build`、`size` 和 64 位小写十六进制 `sha256`，可附 `notes`。例如 `v0.22.12` 对应 `0 × 1000000 + 22 × 1000 + 12 = 22012`。清单上限 32 KiB，外层响应上限 44 KiB。应用通过校验后切换启动槽，启动自检与[ESP-IDF 回滚](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/system/ota.html)配合。

备份记录至少含 `id`、`filename`、`sha256`、`configVersion` 和 `size`。ID 为 24 位 URL 安全字符，配置版本为 `mlx-nvs-1`。测试报文见 [backup_test.c](../firmware/tests/backup_test.c) 和 [ota_manifest.c](../firmware/tests/ota_manifest.c)。
