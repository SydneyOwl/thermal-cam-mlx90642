# 固件构建工具

[English](README.en.md)

[构建与 USB 打包](../../firmware/README.md) · [自建服务与模式切换](../../docs/services.md)

| 文件 | 用途 |
| --- | --- |
| `firmware_version.py` | 读取 CI 注入的 `MLX_VERSION`。本地未指定时查找当前提交的版本标签，缺少标签时从更新记录读取版本 |
| `pio_ota.py`、`ota_config.py` | 编译前生成配置头和模式标记。默认不查找本机配置文件 |
| `build_mode.py` | 分隔公开、私有和离线测试三类输出，检查镜像标记 |
| `package.py` | 检查 PlatformIO 或原生 ESP-IDF 构建，导出分段镜像和 SHA256SUMS |
| `deliver.py` | 核对 PlatformIO 分段镜像，只将三个 BIN 写入 ZIP，校验值和许可保存在注释中，回读验证 |
| `font.py` | 根据 GNU Unifont 16.0.04 和源码字符集更新 `font.inc` |
| `test_firmware_version.py` | 检查 CI 版本、标签、源码包回退和无效输入 |
| `test_ota_config.py` | 用临时合成配置测试默认模式、地址校验和构建隔离 |

普通构建无需运行字库生成器。修改字形时，在 `firmware/` 运行 `python ../tools/firmware-build/font.py <unifont-16.0.04.hex.gz 的路径>`。脚本核对文件摘要。保存[字库许可](../../firmware/FONT-LICENSE.txt)，再重建固件和模拟器。
