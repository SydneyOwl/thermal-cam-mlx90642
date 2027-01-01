# Building and flashing the firmware

[简体中文](README.md) · [Project home](../README.en.md) · [Wiring](../docs/hardware.md) · [USB upgrade](#usb-upgrade) · [OTA setup](../docs/services.md) · [Development and tests](../docs/development.md)

Target boards are the LCDWiki ES3C28P and ES3N28P V1.0 with an ESP32-S3, 16 MB flash and 8 MB OPI PSRAM. Keep `tools/` alongside `firmware/`. The build and USB utilities use relative paths.

## 1. Build the public firmware

Local builds use the version tag on the current commit. For an untagged checkout or a source archive, the first versioned level-two heading in the [changelog](../CHANGELOG.md) supplies the version. To override it, set `$env:MLX_VERSION = '1.2.3'` before building and keep it set through packaging. Clear it with `$env:MLX_VERSION = $null` to resume automatic selection.

Install [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html) or use a PlatformIO terminal. The examples assume Windows, PowerShell 7 and the default PlatformIO installation. Run all commands from `firmware/`. The examples below start with the default Chinese build. For English, use `es3x28p-en` throughout and see [Bilingual releases](#bilingual-releases).

```powershell
pio --version
$env:MLX_RD_CONFIG = $null
$env:MLX_OTA_OFFLINE_TEST = $null
pio run -e es3x28p
if ($LASTEXITCODE) { throw 'Firmware build failed' }
Get-Content .pio/build/es3x28p/rd_build_mode.txt
```

[platformio.ini](platformio.ini) pins `espressif32@6.12.0` with ESP-IDF 5.5.0. The first build downloads the framework and toolchain. The thermal driver and font ship with the repository. See [third-party notices](../THIRD_PARTY.md). Keep generated `sdkconfig.es3x28p`, `sdkconfig.es3x28p-en` and `.pio/` out of Git.

The commands clear RD and offline test options for the current terminal, leaving configuration files intact. **Check that the final line reads `public` before distributing a build.** All modes within an environment share the same output path, for example `.pio/build/es3x28p/firmware.bin`. A `configured` image contains device credentials and must stay private.

`firmware.bin` contains the application alone. **Never flash it at 0x0.**

## 2. Choose an installation method

| Device state | Procedure |
| --- | --- |
| Confirmed blank board | Use the [release BIN files](../README.en.md#firmware-download-and-installation) or the PlatformIO commands below. |
| Running this project's dual-slot firmware | Download or build a complete ZIP and follow [USB upgrade](#usb-upgrade) to preserve settings. |
| Different project, unknown partitions, flash encryption or secure boot | Identify the existing setup and make a recoverable backup first. The standard upgrade tool does not handle these cases. |

### First installation on a blank board

Connect the display board's USB data port, close serial monitors and replace COM7 with the port listed on your system. The upload writes the bootloader, partition table and application. To install English, replace `es3x28p` with `es3x28p-en`.

```powershell
pio device list
pio run -e es3x28p -t upload --upload-port COM7
```

The touchscreen board opens the home screen. Check **Settings → Maintenance → Device info**, then open **Camera** to verify the sensor and frame rate. The non-touch board opens live view directly. Application serial logs are off by default, so a quiet terminal is normal.

### Make a USB package

```powershell
$pioRoot = if ($env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR } else { Join-Path $HOME '.platformio' }
$py = Join-Path $pioRoot 'penv\Scripts\python.exe'
& $py -B -X utf8 ../tools/firmware-build/package.py --platformio
if ($LASTEXITCODE) { throw 'Image checks failed' }
& $py -B -X utf8 ../tools/firmware-build/deliver.py
if ($LASTEXITCODE) { throw 'USB packaging failed' }
```

Both commands must succeed. The first checks the project, application version, partition layout, image digests and build mode. It stages the images in `release/platformio/vX.Y.Z/`. The second creates `release/mlx90642-es3x28p-vX.Y.Z-usb.zip` and verifies its contents by reading them back. The only entries are the bootloader, partition table and application BIN files. The ZIP comment carries the digests and license notices. Preserve the original ZIP.

Use the complete ZIP or the staging directory created by `package.py` for upgrades. A plain directory of extracted BIN files lacks the staging metadata. Use `-Package` to select the intended build when several packages exist.

## Bilingual releases

The Chinese and English environments have separate build directories and sdkconfig files. For English, define `$py` as above and run the following commands in the same terminal.

```powershell
pio run -e es3x28p-en
if ($LASTEXITCODE) { throw 'English build failed' }
Get-Content .pio/build/es3x28p-en/rd_build_mode.txt
& $py -B -X utf8 ../tools/firmware-build/package.py --platformio --english
if ($LASTEXITCODE) { throw 'English image checks failed' }
& $py -B -X utf8 ../tools/firmware-build/deliver.py --english
if ($LASTEXITCODE) { throw 'English USB packaging failed' }
```

The English ZIP in `release/en/` ends in `-en-usb.zip`. Pass its path explicitly to `-Package`. Without a path, the repository script selects the Chinese build.

To test both environments, run [Bilingual firmware](../.github/workflows/firmware.yml) manually and enter `X.Y.Z`. It only creates test artifacts. Push a `vX.Y.Z` tag to publish. CI removes the leading `v` and supplies `MLX_VERSION` to the build and packaging tools. Use integers from 0 to 999 without leading zeros. Once both public builds pass, GitHub Releases receives `-zh-usb.zip` and `-en-usb.zip` with SHA-256 digests in the release notes. Local Chinese packages retain the shorter `-usb.zip` suffix.

## USB upgrade

For an existing compatible camera, the tool checks the ESP32-S3, 16 MB flash, device identity, security state, partition table and installed application. For a blank board, use [first installation](#first-installation-on-a-blank-board).

1. On Windows, use PowerShell and PlatformIO Core with the project's platform installed. Building once installs esptool 4.9.x and pyserial. The script looks under `%USERPROFILE%\.platformio` or `PLATFORMIO_CORE_DIR`.
2. Download the original ZIP from a trusted release. Compare `Get-FileHash .\filename.zip` with the SHA-256 in the release notes. Offline test builds cannot be flashed. Keep configured builds private.
3. Stop recording, back up important files, eject the SD card via **Settings → Storage → Eject**, close serial monitors and connect the USB data port.
4. Download the matching repository source. Open PowerShell in `firmware/` and replace the version, language, file path and COM port. Leave the ZIP intact. The flashing script is in the repository.

`-WhatIf` previews the port and path without connecting or validating the image. Check the preview before running the final command. Keep power connected.

```powershell
$zip = "C:\Downloads\mlx90642-es3x28p-vX.Y.Z-en-usb.zip"
pio device list
.\flash.ps1 -Port COM7 -Package $zip -WhatIf
.\flash.ps1 -Port COM7 -Package $zip
```

The upgrade tool may display Chinese messages. For an unstable connection, add `-Baud 115200`. If the board or image fails validation, investigate the cause. Retry with an intact ZIP of the same version if file verification fails.

### Recovery and verification

- The tool writes the inactive slot, checks the original application and settings, then changes the boot selection. It stores per-device backups in `%LOCALAPPDATA%\MLX-Flasher\backups`. They contain the original application and settings and may include credentials. Keep them private.
- After a USB interruption, reconnect the same board and retry with the same package. Keep the backups. If backup, partition or device identity checks fail, investigate before proceeding. Avoid a full erase.

Success means write and readback checks passed. Wait for restart and self-test, check **Settings → Maintenance → Device info**, then verify touch calibration, rotation, networking and saved files. No SD reformat is necessary.

Public firmware retains dual-slot USB upgrades and boot rollback. It has no online update or backup credentials. Switching from a private build to a public one removes access to the previous service for updates and restores.

## 3. Wi-Fi updates

The optional [Release Dispatcher (RD)](https://github.com/SydneyOwl/release-dispatcher) server is open source. Follow the [deployment guide](../docs/services.md) to create a project and device credentials. Install a `configured` build over USB once. For subsequent versions, upload the application `firmware.bin` to RD. Keep all images and packages containing credentials private.

## 4. Troubleshooting

- **Missing build scripts.** Download the entire repository, keeping `firmware/` and `tools/` side by side.
- **Stale sdkconfig.** Back up local changes, move the generated `sdkconfig.es3x28p` or `sdkconfig.es3x28p-en` aside, and rebuild with [sdkconfig.defaults](sdkconfig.defaults) in place. Native ESP-IDF users should move `sdkconfig` aside.
- **Build mode mismatch.** Check `MLX_RD_CONFIG` and `MLX_OTA_OFFLINE_TEST` in the current terminal. Rebuild and repackage after returning to public mode. See [self-hosted services](../docs/services.md).
- **No image or wrong orientation.** See [sensor diagnostics](../docs/thermal.md) and [mount orientation](../enclosure-v2/PROBE.md).
