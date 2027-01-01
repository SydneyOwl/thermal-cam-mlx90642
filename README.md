# MLX90642BCB 手持热成像仪

[English README](README.en.md) · [固件下载与使用](#固件下载与使用)

> 笔者和codex老师合作制作出了一款简易手持式热成像仪，实际使用体验不错，分享给大家。readme直接交给codex老师编写了，大概审核了下没大问题；如有错漏请见谅

这是一款基于 ESP32-S3 和 MLX90642BCB 的手持仪器。
32 × 24 个测温点绘制在 320 × 240 的触摸屏上。拍完照片或录像后，可以在相册里换测温点、比较温差、重新调色，或把温度导出成 CSV。

[**固件更新记录**](CHANGELOG.md) · [硬件与接线](docs/hardware.md) · [构建与烧录](firmware/README.md) · [外壳与打印](enclosure-v2/README.md) · [OTA 接入](docs/services.md) · [开发与测试](docs/development.md) · [免责声明](#免责声明)

<table>
<tr>
<td width="59%" align="center"><a href="enclosure-v2/product.png"><img src="enclosure-v2/product.png" width="100%" alt="V2 外壳正反面渲染，屏幕显示热饮杯和背景的两点温差"></a><br>V2 外壳渲染</td>
<td width="41%" align="center"><a href="docs/images/device-photo.webp"><img src="docs/images/device-photo.webp" width="100%" alt="白色手持热成像仪实拍，屏幕显示实时热像、十字准星和温度色标"></a><br>实机热像，外壳上的gps天线实际不需要</td>
</tr>
</table>

## 快速开始

下载项目后，可以直接用桌面浏览器打开[交互原型](firmware/prototype.html)，体验实时热像和相册复测。

### 选型与材料

先用 USB 供电试像，准备前三项就够了。

| 物料 | 数量 | 选型要点 |
| --- | --- | --- |
| 屏幕开发板 | 1 块 | 我们用的是 [LCDWiki ES3C28P V1.0](https://www.lcdwiki.com/zh/2.8inch_ESP32-S3_Display)，ESP32-S3 N16R8，2.8 英寸电容触摸屏。ES3N28P 无触摸，适合只看实时热像。 |
| 热像探头 | 1 块 | 选 **MLX90642BCB 原生 I²C 模块**，供电和总线上拉均需兼容 3.3 V。纯串口版无法直连。如需装壳，购买前请核对[小板参考尺寸](enclosure-v2/README.md#打印清单)。 |
| 线材 | 各 1 根 | P4 配套的 1.25 mm 间距 4 针线束、能传数据的 USB-C 线。 |
| 存储卡（选配） | 1 张 | FAT32 格式的 microSD 卡，用于保存照片、录像和 CSV。 |
| 电池（选配） | 1 块 | 带保护板的单节 3.7 V 聚合物锂电池，含封边和保护板不超过 75 × 22 × 8 mm。核对 [JP1 的 1.25 mm 两针插头和极性](enclosure-v2/README.md#其余装配要点)。 |
| 拨动开关（电池版） | 1 个 | V2 外壳按 SS12F15VG6 设计，立式三脚两档、6 mm 柄。购买前[核对尺寸和直流额定电流](enclosure-v2/README.md#送印前确认开关)。 |

### 主板接线

**先拔掉 USB、断开电池。** 将主板背面朝上，USB-C 朝下。只用 USB 试像时，只需接主板左侧 P4 的四根线。探头端按[接线表](docs/hardware.md#p4-接热像探头)和模块丝印逐根核对，线色仅作示意。

![ES3C28P 背面接线。P4 的 3V3、GND、GPIO15、GPIO16 分别接探头 VCC、GND、SCL、SDA。电池正极经开关接 JP1 第 1 脚，负极直接接第 2 脚。](docs/images/es3c28p-connections.png)

电池正极接开关 **COM**，拨到 **I** 时与 COM 导通的脚接 **JP1-1（BAT+）**，剩下一脚悬空。负极直连 **JP1-2（GND）**。插电池前用万用表核对极性。**只有拨到 I 才能充电**，拨到 O 后 USB-C 仍能给主板供电。

### CHRG 充电状态飞线（选配）

要让主页显示「充电中」，从 **R11 的非接地端（CHRG）** 引一根细绝缘线到 **P3 第 1 脚（GPIO2）**。不接这根线也能充电。

![CHRG 飞线位置与充电电路放大图。断电后，找到 R11 上与 U2 第 1 脚直通且不接地的焊盘，接到 P3 的 IO2。](docs/images/es3c28p-chrg.png)

**紫点是推定焊点。** 断电后用万用表通断档确认该端与 U2（TP4054）第 1 脚直通、与 GND 不直通。保留 R11，无法确认就跳过。详见[焊接与上电验证](docs/hardware.md#充电状态飞线)。

两图基于 LCDWiki 的 [ES3C28P 背面图](https://www.lcdwiki.com/images/3/35/ES3C28P-04.png)标注，接口定义见 [V1.0 原理图](https://www.lcdwiki.com/res/ES3C28P/2.8inch_ESP32-S3_Display_Schematic.pdf)。

### 试像与打印

1. **先接线试像。** 断电后按[接线表](docs/hardware.md)把探头接到 P4，再用 USB [烧录固件](firmware/README.md)。打开「热像仪」，移动手掌，根据热点移动方向[确定探头小板朝向](enclosure-v2/PROBE.md#先确定自己的方向)。
2. **打印外壳。** 这台实机用的是 **FDM 打印、PETG 材料、25% 填充**。按下图选 A 或 B，将[清单中的 STL](enclosure-v2/README.md#打印清单)按毫米、100% 比例各打印 1 件。整机 3MF 仅供查看装配。
3. **准备螺丝。** 选塑料专用盘头自攻螺丝。机身用 2.5 × 6 mm 共 11 颗。探头座用 2.0 × 6 mm，A 竖装需 4 颗，B 横装需 2 颗和少量低温热熔胶。

## 整机爆炸图

![V2 整机爆炸图。左侧为共用机身，右侧分别展示 A 原座竖装配背夹、B 横槽座横装配板边点胶](enclosure-v2/exploded-options.png)

握住手柄、面向屏幕。小板长边与屏幕上沿**垂直**时选 [A 原座竖装](enclosure-v2/PROBE.md#原座竖装)，用背夹固定，共 5 个打印件。长边与屏幕上沿**平行**时选 [B 横槽座横装](enclosure-v2/PROBE.md#横槽版)，在板边点胶，共 4 个打印件。

[查看高清爆炸图](enclosure-v2/exploded-options.png) · [打印清单](enclosure-v2/README.md#打印清单) · [视场角与遮挡](enclosure-v2/PROBE.md#视场角与遮挡) · [合盖间隙](enclosure-v2/PROBE.md#合盖间隙)

## 开源版界面

下面的画面截自开源版 [离线模拟器](firmware/prototype.html)，分辨率与设备屏幕相同，均为 320 × 240。热源、声音和网络状态均为模拟输入。

| 四个入口 | 实时热像 · 彩虹配色 | 相册复测 · 两点温差 |
| :---: | :---: | :---: |
| ![主页上排是热像仪和频谱仪，下排是相册和系统设置](docs/images/home.png) | ![模拟热源与温度色标](docs/images/thermal.png) | ![热饮杯与背景的温差为 39.0 °C](docs/images/compare.png) |

| 芯片升温回放 | 60 秒温度趋势 | 人声频谱 · 峰值保持 |
| :---: | :---: | :---: |
| ![回放芯片升温录像，可暂停逐帧复测](docs/images/playback.png) | ![中心温度随时间变化的曲线](docs/images/trend.png) | ![青色是当前频谱，黄色是各频点的峰值](docs/images/spectrum.png) |

无触摸的 ES3N28P 开机直接显示热像，无法使用触摸菜单。

## 固件下载与使用

在仓库 **Releases** 中下载 `*-zh-usb.zip`（中文）或 `*-en-usb.zip`（英文）。语言在编译时确定，换语言需刷对应包。用 `Get-FileHash .\文件名.zip` 对照发布说明中的 SHA-256。每个 ZIP 只有引导程序、分区表和应用三个 BIN。使用屏幕板 USB 数据口，关闭串口监视器，将 `COM7` 换成实际端口。

**确认是空白板时**，将对应语言的 ZIP 解压到独立目录，在该目录打开 PowerShell，把 `X.Y.Z` 换成文件名里的版本号。以下命令适用于 LCDWiki ES3C28P / ES3N28P V1.0、16 MB Flash。引导程序写入 `0x0`，分区表写入 `0x8000`，应用写入 `0x10000`。**切勿把应用 BIN 写到 0x0。**

```powershell
python -m pip install "esptool==4.9.0"
$base = "mlx90642-es3x28p-vX.Y.Z"
python -m esptool --chip esp32s3 --port COM7 --baud 460800 write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 "$base-bootloader.bin" 0x8000 "$base-partitions.bin" 0x10000 "$base-app.bin"
```

**已有本项目固件或要切换语言时**，先结束录像、备份重要文件并安全弹出 SD 卡。安装 PlatformIO 和项目依赖，在对应版本源码的 `firmware/` 目录打开 PowerShell，将 `$zip` 改为下载的完整 ZIP 路径，保留原包不解压。脚本来自源码仓库。先用 `-WhatIf` 预览，确认后执行最后一条命令，保持供电。

```powershell
$zip = "C:\Downloads\mlx90642-es3x28p-vX.Y.Z-zh-usb.zip"
pio device list
.\flash.ps1 -Port COM7 -Package $zip -WhatIf
.\flash.ps1 -Port COM7 -Package $zip
```

详见[初装与保留设置升级](firmware/README.md#usb-升级)。其他项目、分区未知、启用安全启动或 Flash 加密的板子请先确认原方案。

1. 进入「热像仪」，点右上角齿轮 →「测温」。点测可选单个测温点，区域模式依次选两个对角并确认，底栏会显示最低、平均和最高温度。
2. 插入 FAT32 格式的 microSD 卡。在齿轮 →「照片格式」选择「BMP + THM」，保留温度数据。点右侧色标展开工具栏，可冻结画面、拍照或录像。录像结束点「停止」，等待保存完成。
3. 回到「相册」，打开照片或暂停录像，进入「复测」→「两点温差」，分别选 A、B 点查看 B 减 A 的温差。也可以重新调色或导出 CSV。取卡前到「系统设置」→「存储管理」点「安全弹出」。

## 从源码编译

在仓库根目录打开 PowerShell，安装 [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html) 后运行下列命令。首次构建需要联网下载工具链和 ESP-IDF 框架。命令只编译固件。

```powershell
cd firmware
pio run -e es3x28p
```

英文版将最后一行换成 `pio run -e es3x28p-en`。两种语言的[打包和自动发布步骤](firmware/README.md#双语发布)使用同一个版本号。推送 `vX.Y.Z` 标签即可发布，CI 自动写入版本号。

公开构建不需要密钥，**OTA 和云备份默认关闭**。USB 升级、局域网传输和设备调试都可以独立使用。

需要通过 Wi-Fi 更新时，可以部署我们开源的服务端 [Release Dispatcher（RD）](https://github.com/SydneyOwl/release-dispatcher)。[图文接入指南](docs/services.md)介绍了如何用 USB 完成首次接入、在 RD 网页发布新版，以及在设备上检查和安装更新。

## 使用与开发

| 想做什么 | 从哪里看 |
| --- | --- |
| 准备物料，接好 P4 四根线 | [硬件清单与上电检查](docs/hardware.md) |
| 选探头方向，导出模型，核对螺丝 | [探头安装](enclosure-v2/PROBE.md) · [整机装配](enclosure-v2/README.md) |
| 烧录新板，保留设置升级旧板 | [构建与打包](firmware/README.md) · [USB 操作说明](firmware/README.md#usb-升级) |
| 拍照录像，复测和导出温度 | [热像与相册](docs/thermal.md) |
| 校准触摸，设置亮度与待机，查看电池状态 | [系统与电源](docs/system.md) |
| 连接 Wi-Fi，整理 SD 卡，使用 FTP 和远程调试 | [连接、存储与隐私](docs/connectivity.md) |
| 查看麦克风频谱、峰值和瀑布图 | [频谱仪](docs/spectrum.md) |
| 部署 RD、发布 OTA 和备份设备设置 | [首次接入](docs/services.md) · [发布下一版](docs/services.md#发布下一版) · [云备份与还原](docs/services.md#云备份与还原) |
| 修改代码，重建模拟器，运行测试 | [开发指南](docs/development.md) · [配套工具](tools/README.md) |

## 扩展（本固件中不包含！！）

> 由于笔者的闲置模块太多了，刚好这个开发板的io还是比较丰富的，于是忍不住塞了一堆模块上去，例如bme680/bd+gps...

我们在自用版上做了定位与轨迹、环境数据和影音中心。下面的截图来自**自用版固件的模拟器**，使用虚拟传感器读数、示例行程和曲目。开源固件和随附模拟器均不含这三项功能。

#### 实机装配照片

下面照片记录自用版外壳打开后的装配状态，可以看到主板、电池、热像探头、GPS、BME680、扬声器和开关的布线。照片仅用于展示扩展模块的装配参考，开源固件默认不包含这些模块。

<p align="center">
  <img src="docs/images/extensions/hardware-assembly.jpg" width="560" alt="打开外壳后的实机装配照片，展示主板、电池、热像探头和扩展模块的布线">
</p>

| 定位与轨迹 | 环境数据 | 影音中心 |
| :---: | :---: | :---: |
| ![自用版模拟器的卫星图，按星座显示参与定位与可见的卫星数](docs/images/extensions/satellites.png) | ![自用版模拟器的 BME680 温湿度、气压、气体电阻和露点读数](docs/images/extensions/environment.png) | ![自用版模拟器中的本地音乐、网络电视和电台入口](docs/images/extensions/media.png) |
| 用串口接入 GPS 模块，查看卫星分布，记录行程。 | 通过 I²C 读取 BME680，观察温湿度和气压变化。 | 从 SD 卡播放音乐，或收听电台、观看网络电视。 |

### 从记录行程到回放

行程电脑显示速度、里程和移动时间。保存后可以回看全程，也可以拖动进度条，放大某个弯道，查看每个采样点落在哪里。

| 行程电脑 | 全程回放 | 放大转弯处 |
| :---: | :---: | :---: |
| ![自用版模拟器的行程电脑，显示模拟速度、移动里程和记录时长](docs/images/extensions/trip.png) | ![自用版模拟器回放示例行程，蓝线标出已走路段，橙色箭头标出回放位置](docs/images/extensions/track-overview.png) | ![同一回放时刻放大路口，圆点标出转弯前后的采样位置](docs/images/extensions/track-points.png) |

两张地图都停在示例行程的 **15 分 23 秒**。这条虚构路线分为两段，共 239 个点，没有使用实机定位记录。

<details>
<summary>查看信号强度、静态定位测试和轨迹导出</summary>

| 各卫星信号强度 | 静止采样 30 秒 | 导出行程 |
| :---: | :---: | :---: |
| ![自用版模拟器按 GPS 和北斗分组显示每颗卫星的信号强度](docs/images/extensions/signal.png) | ![自用版模拟器的静态测试，左侧为散点，右侧为 30 个样本的统计](docs/images/extensions/scatter.png) | ![自用版模拟器提供分段 GPX、原始点 CSV、行程摘要和停留清单](docs/images/extensions/track-export.png) |

装壳前后，可以在同一位置、同一朝向各测一轮，比较有效点比例和散点分布。R95 表示以平均位置为中心、覆盖 95% 采样点的半径，适合比较点有多集中。判断位置偏差还需要已知参考点。

保存行程时，要协调轨迹、热像存档和 FTP 对 SD 卡的访问。对外分享 GPX 或 CSV 前，请检查起终点、时间和途中停留位置。

</details>

<details>
<summary>查看环境校准、本地音乐和网络电台</summary>

| 温湿度校准 | 本地音乐 | 网络电台 |
| :---: | :---: | :---: |
| ![自用版模拟器调整温度与湿度偏移](docs/images/extensions/offsets.png) | ![自用版模拟器播放 SD 卡示例曲目](docs/images/extensions/player.png) | ![自用版模拟器播放示例电台，提供后台播放与熄屏收听](docs/images/extensions/radio.png) |

- **环境采集**　传感器要有通风空间，尽量远离主板和电池热源。和热像探头共用 I²C 总线时，要协调采样时序。
- **音频播放**　先测试播放和频谱采样之间的硬件切换，再评估解码、网络缓冲和内存开销。

</details>

想自己增加一个入口，可以从[频谱仪](docs/spectrum.md)读起。实机与模拟器共用[界面绘制](firmware/src/ui.c)和[触摸响应](firmware/src/controls.c)代码。[采集模式切换](firmware/src/instrument.c)负责让探头和麦克风交替工作。建议先用模拟数据验证进入、退出和异常恢复，再接入硬件。构建和测试命令见[开发指南](docs/development.md)。

## 免责声明

本项目的固件、工具、文档和外壳模型均按现状提供，不作明示或默示担保。请自行评估制作、改装和使用风险。在适用法律允许的范围内，作者和版权持有人对由此造成的设备损坏、数据丢失或其他损失不承担责任。

- **测温与报警**　热图经过插值，实际测温点仍为 32 × 24。反射、表面材质、目标大小和探头温漂都会影响读数。请勿仅凭读数作出医疗判断。高温提示不能替代火灾报警器或安全联锁。
- **探头适配**　即使同为 MLX90642BCB，不同厂商的模块小板尺寸和镜筒位置也可能不同。打印前请自行测量实物，确认与所选探头座匹配。
- **装配与充电**　焊接或改线前，拔掉 USB 并断开电池及其他电源。上电前核对电池极性和开关的直流额定值，合盖时确认电池和线材未受挤压。电池鼓包或异常发热时，立即停止使用和充电。
- **固件与数据**　[烧录前](firmware/README.md#usb-升级)请核对板型和分区，备份设置及重要文件。写错固件或分区可能导致设备无法启动或数据丢失。

## 许可

原创代码、文档、图示和外壳模型采用 [MIT 许可](LICENSE)，© 2026 SydneyOwl。随附驱动、字库、截图中的地图数据和构建时获取的组件适用各自的[第三方许可](THIRD_PARTY.md)。
