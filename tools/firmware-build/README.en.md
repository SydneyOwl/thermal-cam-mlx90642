# Firmware build tools

[简体中文](README.md) · [Build and package for USB](../../firmware/README.en.md) · [Self-hosting and build modes](../../docs/services.md)

| File | Purpose |
| --- | --- |
| `firmware_version.py` | Read `MLX_VERSION` from CI. Local builds without an override use the tag on the current commit or the changelog if no tag is available. |
| `pio_ota.py`, `ota_config.py` | Generate the configuration header and mode marker before compilation. By default these scripts do not search for local configuration files. |
| `build_mode.py` | Separate public, private and offline test outputs and check image markers. |
| `package.py` | Validate PlatformIO or native ESP-IDF builds and export separate images and SHA256SUMS. |
| `deliver.py` | Check the PlatformIO images, write only the three BIN files to the ZIP, store digests and license notices in the ZIP comment and verify the archive by reading it back. |
| `font.py` | Update `font.inc` from GNU Unifont 16.0.04 and the characters used in the source. |
| `test_firmware_version.py` | Test CI versions, tags, source archive fallback and invalid inputs. |
| `test_ota_config.py` | Use temporary synthetic configurations to test default behavior, URL validation and build isolation. |

Ordinary builds use the existing font. To change the glyphs, run `python ../tools/firmware-build/font.py <path-to-unifont-16.0.04.hex.gz>` from `firmware/`. The script checks the source digest. Keep the [font license](../../firmware/FONT-LICENSE.txt) and rebuild both the firmware and the simulator.
