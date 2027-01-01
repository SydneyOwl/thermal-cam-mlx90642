# Companion tools

[简体中文](README.md) · [Project home](../README.en.md) · [Development and tests](../docs/development.md)

| Directory | Purpose | Requirements |
| --- | --- | --- |
| [firmware-build](firmware-build/README.en.md) | Pre-build configuration, font generation, image checks and local USB packaging | PlatformIO's Python |
| [flasher](flasher/README.en.md) | Dual-slot upgrades for existing devices, with a command line and Windows GUI | PlatformIO, esptool 4.9.x and Tk for the GUI |
| [dbg-server](dbg-server/README.en.md) | Diagnostic receiver for a trusted LAN | Python 3.13+, OpenSSL TLS-PSK and Tk for the GUI |

The main firmware build calls the configuration generator in `firmware-build/`. Exporting a USB package also requires `flasher/upgrade.py`.
