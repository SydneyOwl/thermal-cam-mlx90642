# MLX90642BCB handheld thermal camera

[简体中文](README.md) · [Download and flash firmware](#firmware-download-and-installation) · [Using the camera](#take-a-reading-and-review-it)

> I built this simple handheld thermal camera with Codex. I've enjoyed using it, so I'm sharing it here. Codex wrote the README and I gave it a quick review. Please excuse any errors or omissions.

This handheld instrument pairs an ESP32-S3 with an MLX90642BCB. It displays 32 × 24 temperature readings on a 320 × 240 touchscreen. After taking a photo or recording a video, open the album to move the measurement point, compare temperatures, change the palette or export readings to CSV.

[Firmware changes](CHANGELOG.md) · [Hardware and wiring](docs/hardware.md) · [Build and flash](firmware/README.en.md) · [Enclosure and printing](enclosure-v2/README.en.md) · [OTA setup](docs/services.md) · [Development and tests](docs/development.md) · [Disclaimer](#disclaimer)

<table>
<tr>
<td width="59%" align="center"><a href="enclosure-v2/product.png"><img src="enclosure-v2/product.png" width="100%" alt="Front and rear renders of the V2 enclosure with the temperature difference between a hot drink and its surroundings"></a><br>V2 enclosure render</td>
<td width="41%" align="center"><a href="docs/images/device-photo.webp"><img src="docs/images/device-photo.webp" width="100%" alt="White handheld camera showing a live thermal image, crosshair and temperature scale"></a><br>Live view on the camera. The GPS antenna shown here is optional and unused by this firmware.</td>
</tr>
</table>

## Quick start

Download the repository and open the [interactive prototype](firmware/prototype.html) in a desktop browser to try live view and remeasure a saved image. The simulator and the detailed guides under `docs/` are in Chinese.

### Parts and selection

The first three items are enough to test the camera on USB power.

| Item | Quantity | What to look for |
| --- | --- | --- |
| Display board | 1 | We used the [LCDWiki ES3C28P V1.0](https://www.lcdwiki.com/2.8inch_ESP32-S3_Display), an ESP32-S3 N16R8 with 16 MB flash, 8 MB OPI PSRAM and a 2.8-inch capacitive touchscreen. For live view alone, the ES3N28P has no touch input. |
| Thermal sensor | 1 | Choose an **MLX90642BCB module with native I²C**. Its supply and bus pull-ups must support 3.3 V. UART-only modules cannot connect directly. If you plan to print the enclosure, check the [reference board dimensions](enclosure-v2/README.en.md#print-list) before ordering. |
| Cables | 1 each | Four-pin harness with 1.25 mm pitch for P4 and a USB-C data cable. |
| Storage (optional) | 1 | FAT32 microSD card for photos, videos and CSV files. |
| Battery (optional) | 1 | Protected single-cell 3.7 V LiPo, at most 75 × 22 × 8 mm including the sealed edges and protection board. Verify the [two-pin 1.25 mm JP1 plug and polarity](enclosure-v2/README.en.md#other-assembly-notes). |
| Slide switch (battery build) | 1 | V2 fits the SS12F15VG6, an upright three-pin, two-position switch with a 6 mm actuator. Check the [dimensions and DC current rating](enclosure-v2/README.en.md#check-the-switch-before-printing) before buying. |

### Board wiring

**Unplug USB and disconnect the battery first.** Place the board face down with USB-C pointing toward you. For a USB-powered test, connect just the four wires on P4 at the left. Match each wire to the [pin table](docs/hardware.md#p4-接热像探头) and the markings on the sensor board. Wire colors in the diagram are illustrative.

| Board P4 | Sensor |
| --- | --- |
| 3V3 | VCC |
| GND | GND |
| GPIO15 | SCL |
| GPIO16 | SDA |

![Rear wiring of the ES3C28P with P4 connected to the sensor, battery positive through the switch to JP1 pin 1 and negative to pin 2](docs/images/es3c28p-connections.png)

Connect battery positive to **COM** on the switch. Connect the terminal that has continuity with COM in position **I** to **JP1-1 (BAT+)**. Leave the third terminal open. Connect battery negative directly to **JP1-2 (GND)**. Verify polarity with a multimeter before plugging in the battery. **Charging requires position I.** In position O, USB-C can still power the board.

### Optional CHRG jumper

To show **Charging** on the home screen, run a thin insulated wire from the **non-grounded end of R11 (CHRG)** to **P3 pin 1 (GPIO2)**. The battery can charge without this wire.

![CHRG jumper and charging circuit detail. With power disconnected, identify the R11 pad connected to U2 pin 1 and connect it to IO2 on P3.](docs/images/es3c28p-chrg.png)

**The purple dot marks a tentative solder point.** With power disconnected, use continuity mode to confirm that the pad connects directly to pin 1 of U2 (TP4054) and has no direct connection to GND. Leave R11 in place. Skip this modification if you cannot verify the pad. See [soldering and power-on checks](docs/hardware.md#充电状态飞线).

Both diagrams annotate LCDWiki's [rear view of the ES3C28P](https://www.lcdwiki.com/images/3/35/ES3C28P-04.png). The [V1.0 schematic](https://www.lcdwiki.com/res/ES3C28P/2.8inch_ESP32-S3_Display_Schematic.pdf) gives the connector pinouts.

### Test the image and print the case

1. **Test before printing.** With power disconnected, [wire the sensor to P4](docs/hardware.md), then [flash over USB](#firmware-download-and-installation). Open **Camera** and move your hand across the scene. Use the motion of the hot spot to [determine the sensor board orientation](enclosure-v2/PROBE.md#先确定自己的方向).
2. **Print the enclosure.** We used **FDM, PETG and 25% infill**. Choose A or B below and print one of each [listed STL](enclosure-v2/README.en.md#print-list) at 100% scale in millimetres. The complete 3MF is an assembly reference.
3. **Prepare the screws.** Use pan-head self-tapping screws for plastic. The body needs eleven 2.5 × 6 mm screws. The sensor mount takes 2.0 × 6 mm screws. Use four for A, or two plus a little low-temperature hot glue for B.

## Exploded view

![V2 assembly with the common body at left and the vertical mount with retaining clip and horizontal mount with edge adhesive at right](enclosure-v2/exploded-options.png)

Hold the grip with the screen facing you. If the long edge of the sensor board is **perpendicular** to the top of the screen, use [A, the original vertical mount](enclosure-v2/PROBE.md#原座竖装). The rear clip holds the board in place, for five printed parts in total. If the long edge is **parallel** to the top of the screen, use [B, the horizontal slot](enclosure-v2/PROBE.md#横槽版). Secure the edges with small dabs of glue, for four printed parts in total.

[Full-size exploded view](enclosure-v2/exploded-options.png) · [Print list](enclosure-v2/README.en.md#print-list) · [Field of view and obstruction](enclosure-v2/PROBE.md#视场角与遮挡) · [Clearance with the cover fitted](enclosure-v2/PROBE.md#合盖间隙)

## Open-source interface

These screenshots come from the [offline simulator](firmware/prototype.html) at the same 320 × 240 resolution as the device. Heat sources, sound and network status are simulated.

| Home screen | Live view with rainbow palette | Two-point comparison in Album |
| :---: | :---: | :---: |
| ![Camera and Spectrum above Album and Settings](docs/images/home.png) | ![Simulated heat source and temperature scale](docs/images/thermal.png) | ![A hot drink is 39.0 °C warmer than the background](docs/images/compare.png) |

| Chip warming up | 60-second temperature trend | Voice spectrum with peak hold |
| :---: | :---: | :---: |
| ![Pause a recording to inspect each frame](docs/images/playback.png) | ![Center temperature over time](docs/images/trend.png) | ![Current spectrum in cyan and peak at each frequency in yellow](docs/images/spectrum.png) |

The ES3N28P starts directly in live view. Touch menus are unavailable on this board.

## Firmware download and installation

| Interface | PlatformIO environment | GitHub Releases USB package |
| --- | --- | --- |
| English | `es3x28p-en` | `*-en-usb.zip` |
| Simplified Chinese (default) | `es3x28p` | `*-zh-usb.zip` |

Download the ZIP for your language from **Releases**. Compare `Get-FileHash .\filename.zip` with the SHA-256 digest in the release notes. Each ZIP contains three BIN files. Connect the board's USB data port, close any serial monitors and replace `COM7` with the actual port. The language is fixed at build time. To switch languages, use the upgrade procedure below.

**Blank board only.** For a new LCDWiki ES3C28P or ES3N28P V1.0 with 16 MB flash, extract one ZIP into its own folder. Open PowerShell there and replace `X.Y.Z` with the version in the BIN filenames. The bootloader goes at `0x0`, the partition table at `0x8000` and the application at `0x10000`. **Never write the application BIN at 0x0.**

```powershell
python -m pip install "esptool==4.9.0"
$base = "mlx90642-es3x28p-vX.Y.Z"
python -m esptool --chip esp32s3 --port COM7 --baud 460800 write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 "$base-bootloader.bin" 0x8000 "$base-partitions.bin" 0x10000 "$base-app.bin"
```

**Existing camera or language change.** Stop recording, back up important files and eject the SD card. Install PlatformIO and the project dependencies. Open PowerShell in `firmware/` in the matching source checkout. The script lives in the repository. Point `$zip` at the intact download. Preview with `-WhatIf` first, then run the final command and keep power connected.

```powershell
$zip = "C:\Downloads\mlx90642-es3x28p-vX.Y.Z-en-usb.zip"
pio device list
.\flash.ps1 -Port COM7 -Package $zip -WhatIf
.\flash.ps1 -Port COM7 -Package $zip
```

See the [USB upgrade guide](firmware/README.en.md#usb-upgrade) for prerequisites and recovery. Stop if the board runs another project, has unknown partitions, secure boot or flash encryption.

### Take a reading and review it

1. Open **Camera**. Tap the gear in the upper right → **Measure**. Choose **Center** for a
   2 × 2 average, **Spot** for one sensor pixel or **Area** for the minimum,
   average and maximum inside two opposite corners. Confirm with **OK**.
2. Open the gear → **Display** to change **Palette** or **Scale**.
   Return to the gear menu. Under **Photo type**, choose **BMP + THM** to retain temperature data.
   BMP alone saves a picture for viewing only.
3. Tap the color scale on the right to show the toolbar. Use **Hold** to
   freeze the frame, **Snap** for a photo or **Video** to record. Tap
   **Stop** and wait for the save to finish.
4. Open **Album** and select a photo or pause a clip. Use **Review → Delta**
   to set A and B. The difference is B minus A. Choose **CSV** to export
   readings to the card. Use **Settings → Storage → Eject** before removal.
5. For audio, open **Spectrum** and select a frequency band. The microphone
   and thermal sensor take turns acquiring data.

## Build from source

Download the entire repository and install [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html).
In PowerShell at the repository root, build the English public firmware.
The first build downloads ESP-IDF and the toolchain.

```powershell
cd firmware
$env:MLX_RD_CONFIG = $null
$env:MLX_OTA_OFFLINE_TEST = $null
pio run -e es3x28p-en
```

This only builds the firmware. For Chinese, use `pio run -e es3x28p` instead. Both languages use the same version for [packaging and releases](firmware/README.en.md#bilingual-releases).

### First installation on a blank board

Connect the USB data port and close serial monitors. Run `pio device list` and replace COM7 below with the listed port.
This writes the bootloader, partition table and application. Use the
upgrade guide above for an existing installation.

```powershell
pio run -e es3x28p-en -t upload --upload-port COM7
```

Check **Settings → Maintenance → Device info** after startup. Serial logging
is off by default. If the sensor is missing, disconnect power and recheck
SDA, SCL, ground and supply against the table.

Public builds need no keys. **OTA and cloud backups are off by default.** USB upgrades, LAN transfers and debugging work independently. For Wi-Fi updates, deploy our open-source [Release Dispatcher (RD)](https://github.com/SydneyOwl/release-dispatcher). The [illustrated setup guide](docs/services.md) covers initial configuration over USB, publishing from the RD web interface and checking for and installing updates on the camera.

### Release builds

Push a `vX.Y.Z` tag to publish both verified packages and their SHA-256 digests in
one GitHub Release. [CI](.github/workflows/firmware.yml) strips the leading
`v` and sets `MLX_VERSION` for compilation and packaging. Each component
must be 0–999 with no leading zeros. For a test build, run the workflow
manually and enter `X.Y.Z`. This only creates workflow artifacts.

Local builds use the version tag on the current commit or, if unavailable,
the first version heading in [CHANGELOG.md](CHANGELOG.md). To override it,
set `$env:MLX_VERSION = '1.2.3'` before building and keep it set through packaging.

## Usage and development

| Task | Guide |
| --- | --- |
| Choose parts and connect the four P4 wires | [Hardware and power-on checks](docs/hardware.md) |
| Orient the sensor, export models and check the screws | [Sensor mounting](enclosure-v2/PROBE.md) · [Enclosure assembly](enclosure-v2/README.en.md) |
| Flash a blank board or upgrade while keeping settings | [Build and package](firmware/README.en.md) · [USB instructions](firmware/README.en.md#usb-upgrade) |
| Take photos, record video, remeasure and export temperatures | [Thermal view and album](docs/thermal.md) |
| Calibrate touch, set brightness and sleep, check battery status | [System and power](docs/system.md) |
| Connect Wi-Fi, manage SD files, use FTP and remote debugging | [Connectivity, storage and privacy](docs/connectivity.md) |
| Inspect the microphone spectrum, peaks and waterfall | [Spectrum analyzer](docs/spectrum.md) |
| Deploy RD, release OTA updates and back up settings | [First connection](docs/services.md) · [Publish the next release](docs/services.md#发布下一版) · [Cloud backup and restore](docs/services.md#云备份与还原) |
| Modify code, rebuild the simulator and run tests | [Development guide](docs/development.md) · [Tools](tools/README.en.md) |

## Extensions in the author's personal build

> I had a lot of spare modules and this board has plenty of I/O pins, so I couldn't resist adding a few extras, including a BME680 and a BeiDou/GPS receiver.

**The open-source firmware and its simulator do not include positioning and tracks, environmental readings or the media center.** The screenshots below come from the simulator for our personal build. They use virtual sensor readings, sample trips and sample tracks.

### Inside the assembled device

This photo shows the personal build with the case open. You can see how the main board, battery, thermal sensor, GPS receiver, BME680, speaker and switch are wired. Use it as an assembly reference for experiments. The extra modules are unnecessary for the public build.

<p align="center">
  <img src="docs/images/extensions/hardware-assembly.jpg" width="560" alt="Open enclosure showing the main board, battery, thermal sensor and wiring to the expansion modules">
</p>

| Positioning and tracks | Environmental readings | Media center |
| :---: | :---: | :---: |
| ![Satellites used and visible by constellation](docs/images/extensions/satellites.png) | ![BME680 temperature, humidity, pressure, gas resistance and dew point](docs/images/extensions/environment.png) | ![Local music, internet TV and radio menus](docs/images/extensions/media.png) |
| Connect a GPS module over a serial port to see satellite positions and record a trip. | Read the BME680 over I²C to track temperature, humidity and pressure. | Play music from the SD card, listen to radio or watch internet TV. |

### Recording and replaying a trip

The trip computer shows speed, distance and time in motion. Once you save a trip, you can replay the whole route or drag the timeline and zoom in on a turn to see where each sample falls.

| Trip computer | Full route replay | Close-up of a turn |
| :---: | :---: | :---: |
| ![Simulated speed, distance traveled and recording duration](docs/images/extensions/trip.png) | ![Blue line marking the route traveled and orange arrow showing playback position](docs/images/extensions/track-overview.png) | ![Sample points before and after a turn at the same playback time](docs/images/extensions/track-points.png) |

Both maps are paused at **15 minutes 23 seconds**. The fictional route has two segments and 239 points. It contains no location records from the real device.

<details>
<summary>Signal strength, stationary positioning tests and track export</summary>

| Signal strength by satellite | 30 seconds at rest | Trip export |
| :---: | :---: | :---: |
| ![Satellite signal levels grouped by GPS and BeiDou](docs/images/extensions/signal.png) | ![Scatter plot on the left and statistics for 30 samples on the right](docs/images/extensions/scatter.png) | ![Segmented GPX, raw points in CSV, trip summary and list of stops](docs/images/extensions/track-export.png) |

Run a test before and after fitting the case, keeping the location and orientation the same. Compare the proportion of valid fixes and the scatter plot. R95 is the radius around the mean position that contains 95% of samples. It measures how tightly the fixes cluster. To assess position bias, you also need a known reference point.

Coordinate SD card access between track logging, thermal captures and FTP. Before sharing GPX or CSV files, review start and end locations, timestamps and stops along the way.

</details>

<details>
<summary>Environmental calibration, local music and internet radio</summary>

| Temperature and humidity calibration | Local music | Internet radio |
| :---: | :---: | :---: |
| ![Adjusting temperature and humidity offsets](docs/images/extensions/offsets.png) | ![Sample track playing from the SD card](docs/images/extensions/player.png) | ![Sample radio station with background and screen-off playback](docs/images/extensions/radio.png) |

- **Environmental sensing.** Allow airflow around the sensor and keep it away from heat from the main board and battery. Coordinate sampling times if it shares the thermal sensor's I²C bus.
- **Audio playback.** First test how the hardware switches between playback and spectrum sampling. Then assess decoding, network buffering and memory use.

</details>

To add your own home screen entry, start with the [spectrum analyzer](docs/spectrum.md). The device and simulator share the [drawing code](firmware/src/ui.c) and [touch handlers](firmware/src/controls.c). The [acquisition logic](firmware/src/instrument.c) alternates between the thermal sensor and microphone. Test opening, closing and error recovery with simulated data before connecting hardware. See the [development guide](docs/development.md) for build and test commands.

## Disclaimer

The firmware, tools, documentation and enclosure models are provided as is, without express or implied warranties. Assess the risks of building, modifying and using the device. To the extent permitted by applicable law, the authors and copyright holders accept no liability for equipment damage, data loss or other losses arising from these activities.

- **Temperature readings and alerts.** The image is interpolated from 32 × 24 measured points. Reflections, surface material, target size and sensor drift affect readings. Do not base medical decisions on these readings alone. The high-temperature alert cannot replace a fire alarm or safety interlock.
- **Sensor fit.** Board dimensions and lens barrel positions vary between vendors even for the same MLX90642BCB sensor. Measure your module and check that it fits the chosen mount before printing.
- **Assembly and charging.** Disconnect USB, the battery and any other power sources before soldering or rewiring. Check battery polarity and the switch's DC rating before powering up. Make sure the case does not pinch wires or compress the battery. Stop using and charging the battery immediately if it swells or becomes unusually hot.
- **Firmware and data.** [Before flashing](firmware/README.en.md#usb-upgrade), verify the board and partition layout and back up settings and important files. Writing the wrong firmware or partition table may cause data loss or prevent startup.

## License

Original code, documentation, illustrations and enclosure models are available under the [MIT License](LICENSE), © 2026 SydneyOwl. The bundled drivers, fonts, map data in screenshots and components downloaded during the build are covered by their respective [third-party licenses](THIRD_PARTY.md).
