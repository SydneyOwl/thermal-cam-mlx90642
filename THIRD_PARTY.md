# 第三方组件与许可

仓库根目录的 [MIT 许可](LICENSE) 适用于 SydneyOwl 的原创内容。下列依赖、驱动和字库沿用各自的版权声明及许可。请保留源文件中的原始声明。

## 随源码提供

| 组件 | 位置与来源 | 许可 |
| --- | --- | --- |
| Melexis MLX90642 驱动 | `firmware/components/melexis/` · [Melexis](https://github.com/melexis/mlx90642-library) | [Apache-2.0](firmware/components/melexis/LICENSE) |
| Monocypher 4.0.3 和 Ed25519 扩展 | `firmware/components/monocypher/` · [Monocypher](https://monocypher.org/download/) | [BSD-2-Clause 或 CC0](firmware/components/monocypher/LICENCE.md) |
| GNU Unifont 16.0.04 字形子集 | `firmware/src/font.inc` 和由它生成的模拟器，© 1998–2025 Roman Czyborra、Paul Hardy 及其他贡献者 · [Unifont](https://unifoundry.com/unifont/) | [SIL OFL 1.1](firmware/FONT-LICENSE.txt) |

## 接线图中的主板底图

首页的[整机接线图](docs/images/es3c28p-connections.png)和 [CHRG 飞线图](docs/images/es3c28p-chrg.png)使用了 [LCDWiki ES3C28P 背面渲染图](https://www.lcdwiki.com/images/3/35/ES3C28P-04.png)。本项目添加了接线、局部放大和中文标注。原图版权归原权利人所有，不在本仓库 MIT 许可范围内。

## 文档中的地图

首页自用版模拟器的两张轨迹回放截图（`track-overview.png` 和 `track-points.png`）使用 [© OpenStreetMap contributors](https://www.openstreetmap.org/copyright) 的地图数据，数据许可为 [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/)。截图中的路线由模拟器生成。仓库不包含离线地图包。

## 构建时获取

| 组件 | 固定版本 | 许可文件 |
| --- | --- | --- |
| [ESP-IDF](https://github.com/espressif/esp-idf/tree/v5.5) | 5.5.0 | [框架 Apache-2.0](LICENSES/esp-idf.txt)，其中第三方组件适用各自声明 |

## 构建和测试工具

工具链还会用到 PlatformIO、esptool、Python、pyserial、PyInstaller、Zig 和 Node.js。外壳模型可用 OpenSCAD 编辑。仓库未附这些工具的安装包。单独分发可执行程序时，请核对实际打包版本及其依赖的许可。
