# 硬件与接线

[首页](../README.md) · [构建与烧录](../firmware/README.md) · [探头方向与安装](../enclosure-v2/PROBE.md)

## 最小系统

| 物料 | 规格和用途 |
| --- | --- |
| 屏幕板 | LCDWiki ES3C28P V1.0，ESP32-S3 N16R8、16 MB Flash、8 MB OPI PSRAM、2.8 英寸 ILI9341V。ES3N28P 没有触摸，只适合实时热像 |
| 热像模块 | MLX90642BCB，原生 I²C，模块供电和总线上拉兼容 3.3 V。先确认小板接口，串口转换板不能按此表直连 |
| 连接线 | 对应 P4 的四芯线及可传数据的 USB-C 线。先以 USB 供电试机 |
| 可选配件 | FAT32 microSD 用于保存热像照片、录像和 CSV。试像后再选配外壳、电池和开关 |

板卡接口和尺寸见 [LCDWiki 产品页](https://www.lcdwiki.com/2.8inch_ESP32-S3_Display) 与 [V1.0 原理图](https://www.lcdwiki.com/res/ES3C28P/2.8inch_ESP32-S3_Display_Schematic.pdf)。传感器规格见 [Melexis 数据手册](https://www.melexis.com/-/media/files/documents/datasheets/mlx90642-datasheet-melexis.pdf)。

## P4 接热像探头

**先拔掉 USB、断开电池和所有外部电源。** 按板上脚号和模块丝印核对，插头颜色和两端线序可能不同。下面的脚号只适用于上述屏幕板。请把模块接到 P4 的 3V3，避开 P2 的 5V。

| 屏幕板 P4 | 热像模块 |
| --- | --- |
| 1 · 3V3 | 兼容 3.3 V 的电源输入 |
| 2 · GND | GND |
| 3 · GPIO15 | SCL |
| 4 · GPIO16 | SDA |

固件会尝试 7 位地址 `0x66` 和 `0x33`，并核对传感器配置。

![ES3C28P 的 P4 与热像探头四线接法](images/es3c28p-wiring.svg)

## 首次上电检查

1. 先只连接屏幕板和探头。确认供电极性、无短路后接 USB 数据线，按照[固件指南](../firmware/README.md)写入或升级。
2. 触摸机型进入「热像仪」。检查状态和有效帧率，移动手掌确认热点位置随之变化。探头刚唤醒时先等读数稳定。若显示超时，断电检查 SCL、SDA、共地和接口类型。
3. 在固定探头前做[画面方向检查](../enclosure-v2/PROBE.md)。固件的 180° 屏幕旋转无法修正小板装偏 90° 的情况。
4. 需要保存热像时，插入 FAT32 卡，试拍一张 BMP + THM，在相册里打开并复测。

## 电池与充电状态

首轮验证可只用 USB。选装电池前对照板卡原理图和[外壳装配说明](../enclosure-v2/README.md)，核实单节电池保护、插头极性、可用空间、开关直流额定值和电池允许的充电条件。按本项目的接法，开关拨到 **I** 才能充电。拨到 **O** 会断开电池，USB 仍可给主板供电。

### 充电状态飞线

**R11 非接地端（CHRG） → P3 第 1 脚（GPIO2 / IO2）**。这根线只供固件检测充电状态。电池充电和 GPIO9 电压采样都不需要它。

1. **断电找焊点。** 拔掉 USB，断开电池和其他电源。按 [LCDWiki V1.0 原理图](https://www.lcdwiki.com/res/ES3C28P/2.8inch_ESP32-S3_Display_Schematic.pdf)核对 R11（10 kΩ）。用万用表通断档确认，一端直连 GND，另一端直连 U2（TP4054）第 1 脚 CHRG。选接 CHRG 的一端。若板卡版本或焊点无法确认，请跳过。
2. **接线。** 保留 R11，用一根细绝缘线将 CHRG 端接到 P3 第 1 脚。检查焊点无短路后再接回电池。
3. **验证。** 用未充满的电池，开关拨到 I。进入「系统设置 → [电池诊断](system.md#电池诊断)」，比较插拔 USB 充电器时的 IO2 读数。充电时 IO2 接近 0 mV，主页显示「充电中」。仅凭 USB 主机连接状态无法判断是否在充电。
