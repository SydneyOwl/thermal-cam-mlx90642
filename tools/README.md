# 配套工具

[English](README.en.md)

[项目首页](../README.md) · [开发与测试](../docs/development.md)

| 目录 | 用途 | 运行环境 |
| --- | --- | --- |
| [firmware-build](firmware-build/README.md) | 编译前配置、字库、镜像检查和本地 USB 打包 | PlatformIO 的 Python |
| [flasher](flasher/README.md) | 已有设备双槽升级，含命令行与 Windows 界面 | PlatformIO、esptool 4.9.x，图形版需要 Tk |
| [dbg-server](dbg-server/README.md) | 可信局域网内的诊断接收端 | Python 3.13+，OpenSSL TLS-PSK，图形版需要 Tk |

编译主固件时会调用 `firmware-build/` 的配置生成脚本。导出 USB 包还需要 `flasher/upgrade.py`。
