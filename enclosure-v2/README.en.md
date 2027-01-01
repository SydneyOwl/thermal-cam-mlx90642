# MLX90642BCB handheld enclosure V2

[简体中文](README.md) · [Project home](../README.en.md)

> **Test the image before printing.** Sensor orientation varies between modules. Follow the [orientation check](PROBE.md#先确定自己的方向) to identify the top edge of your board before choosing A or B. The pad locations in the drawings are examples.

## Exploded view

![Shared V2 body and two sensor assemblies. A holds the vertical board with a U-shaped clip. B holds the horizontal board in a slot with glue along the edges.](exploded-options.png)

The left drawing looks from the sensor toward the display. Dashed lines mark the screws. The two smaller views on the right look toward the lens from inside the case, so left and right are reversed relative to the outside view. Face the lens outward and use the top edge you marked during the image test.

[Enlarge the drawing](exploded-options.png) · [A, vertical clip](PROBE.md#原座竖装) · [B, horizontal slot](PROBE.md#横槽版) · [Field of view and interference](PROBE.md#视场角与遮挡)

## Print list

**Measure your module before printing.** Both mounts assume a **16 × 11 × 1.6 mm** board (length × width × thickness) with a centered lens barrel. Vendors use different boards. Check the actual dimensions and lens position. If the board does not fit, [adjust the model before exporting](PROBE.md#修改和导出).

Both options use the [chassis](parts/chassis.stl), [head cover](parts/head.stl) and [grip cover](parts/grip.stl). Pick one row below for the remaining parts. Import STL files in millimetres at 100% scale.

| Long edge when the image is upright | Additional prints | Total prints | 2.0 × 6 mm screws | Assembly references |
| --- | --- | ---: | --- | --- |
| **A, vertical** · perpendicular to the top of the display | [Original mount](parts/optic.stl) and [U-shaped clip](parts/retainer.stl) | 5 | 2 outside, 2 inside | [Vertical 3MF](MLX90642BCB-v2.3mf) · [Clip drawing](probe-assembly.png) |
| **B, horizontal** · parallel to the top of the display | [Horizontal mount](optional/optic-landscape.stl) | 4 | 2 outside only | [Horizontal 3MF](optional/MLX90642BCB-v2-landscape.3mf) · [Slot cross-section](optional/optic-landscape.png) |

Both builds also need **eleven 2.5 × 6 mm self-tapping screws**, four for the board, four for the head cover and three for the grip cover. The case measures 101 mm wide, 178 mm tall and 28 mm thick. Maximum thickness including the sensor mount is 32.2 mm, excluding the front actuator. The full 3MF shows the assembly. Its board, battery, switch, sensor and screws are placeholders. Print the individual STLs.

[OpenSCAD source](enclosure.scad) · [Mechanical details](details.png) · [Exterior](product.png) · [Wiring list](../docs/hardware.md)

## Lettering and print orientation

![Head detail with Thermal Imager on the front bezel and an unmarked rear cover and sensor mount](head-detail.png)

The front bezel has **Thermal Imager** centered on the display opening. The 0.60 mm engraving is part of `chassis.stl`. The rear cover `head.stl` has no lettering. The image shows the vertical mount and the heat sink example from the open-source simulator.

Lay the parts flat as oriented in the STL, with the engraved face of the chassis down. Use a smooth build plate and check the opening inside the lowercase e in the slicer preview. Re-exporting the bezel requires Arial Bold. Set `engrave_labels=false` to disable lettering.

![USB-C cutout, open cable clips, SS12F15VG6 switch seat and reinforced grip screw bosses](details.png)

## Check the switch before printing

The chassis fits an **SS12F15VG6, upright, three pins, two positions, 6 mm actuator**. For the older C&K part, set `switch_type="1101M1S3ZQE2"` and `part="chassis"` in OpenSCAD and export the chassis again. The two switch seats differ. All other printed parts are shared.

**Verify the current rating first.** The seller's image lists several ratings without tying them to specific part numbers. The [LCDWiki board specifications](https://www.lcdwiki.com/2.8inch_ESP32-S3_Display) give a charging current of about 290 mA. Contacts in series with battery positive also carry peak load current and switching transients. A 0.1 A rating is insufficient. A 0.3 A rating leaves little margin over charging current alone. Check the exact switch's DC rating and the maximum load of the assembled unit before using it in series.

| Mounting dimension | Value |
| --- | --- |
| Overall length including ears, body length × width × height | 19.6 mm, 11.5 × 5.5 × 5.0 mm |
| Clear distance between end stops, clear width | 20.30 mm, 6.20 mm |
| Actuator section, travel, case opening | 3 × 3 mm, 3.2 mm, 7.6 × 4.4 mm |
| Mounting face depth below exterior, exposed actuator | 3.0 mm, about 3.0 mm |

The dimension drawing and product photo disagree on mounting-hole spacing. The model locates the switch with stops on four sides and leaves the ear holes unused. The 3MF shows reference holes at 15 mm centers with a diameter of 2.2 mm. Before printing, measure the overall length across the ears, body width and actuator travel. Batch variation may exceed the nominal 0.35 mm clearance on each side.

## Mount the sensor

For A, insert the board into the vertical slot and fit the U-shaped clip. For B, lay the board in the horizontal slot, check orientation and clearance, then apply small dabs of glue along the edges. Temporarily secure the board and test the cover with power disconnected. Check [clearance for solder joints, wire bends and screw heads](PROBE.md#合盖间隙). Power up and aim at a uniform wall to [check all four corners for obstruction](PROBE.md#视场角与遮挡).

## Two screw sizes, no pre-tapping

Use **pan-head self-tapping screws for plastic with a short lead-in**. Sizes are outside thread diameter × length under the head. No nuts or washers are required.

| Size | Quantity | Location | Maximum head diameter × height |
| --- | ---: | --- | --- |
| 2.0 × 6 mm | 2 or 4 | 2 outside the sensor mount, 2 more for the vertical clip only | 4.0 × 1.6 mm |
| 2.5 × 6 mm | 11 | 4 for the board, 4 for the head cover, 3 for the grip cover | 5.0 × 2.0 mm |

All 15 pilot holes in the vertical build have a lead-in. Straight bore diameters are 1.65 and 2.05 mm. Refer to the [EJOT design guide](https://www.ejot.sk/medias/sys_master/Industry_Flyer/Industry_Flyer/h11/hc7/9331662782494/EJOT-DELTA-PT-Flyer-08.23-en.pdf#page=1) and check the actual thread profile, material and printed holes. Ordinary metric machine screws are unsuitable. Tighten gently by hand and stop when seated. If a screw binds early, back it out and inspect the hole.

| Location | Nominal penetration | Maximum length in straight bore | Tip clearance |
| --- | ---: | ---: | ---: |
| Head and grip covers | 3.80 mm | 3.175 mm | 1.20 mm |
| Main board | 4.40 mm | 3.775 mm | 1.30 mm |
| Outside of sensor mount | 4.60 mm | 4.10 mm | 1.45 mm |
| Inside of clip | 4.90 mm | 4.40 mm | 0.80 mm |

Subtract the screw's lead-in from the length in the straight bore to estimate thread engagement. The four main board bosses have 5.70 mm deep pilot holes with 1.00 mm of plastic below. With a 1.60 mm board and a 6.00 mm screw, tip clearance is 5.70 + 1.60 − 6.00 = 1.30 mm. If the hole is 0.10 mm shallower, the board 0.10 mm thinner and the screw 0.10 mm longer, clearance falls to 1.00 mm. This is a tolerance example. The two blind holes for the sensor mount in the head cover have 1.05 mm thick bottoms.

## Other assembly notes

- **Display and main board.** The four support surfaces sit 6.70 mm behind the front face, 0.75 mm deeper than the initial V2 design. Two short guides at the end opposite USB and one at the top help alignment. Align the display and connectors, then tighten gently in a diagonal sequence. The ES3C28P screen sits 2.40 mm below the surface with 0.45 mm to the recess step. The ES3N28P values are 3.90 and 1.95 mm. Change `touch_display` in OpenSCAD to switch models and select `fit` to inspect the interior.
- **Openings.** Facing the screen, USB-C is on the left. The U-shaped cutout reaches the case seam. The top microSD slot measures 15.7 × 3.8 mm and the ribbon cable and ventilation slot measures 26 × 3.8 mm, with a 5 mm gap. Both centers moved with the board to Z = 9.45 mm. The card socket sits deep inside. Removal by hand still needs testing.
- **Sensor clearance.** The model assumes a maximum component height of 4.70 mm on the rear of the main board. If solder tails and bent leads extend 3 mm behind the sensor board, conservative clearance is 1.30 mm for A and 1.50 mm for B. After changes to `solder_tail` or related parameters, the model stops generating if [cover clearance](PROBE.md#合盖间隙) falls below 1 mm.
- **Switch.** With power disconnected, check that the actuator moves freely to both positions. After verifying the rating, disconnect the battery and USB, identify COM and the contact closed in position I with a multimeter, then solder, insulate and allow the joints to cool. Seat the switch between the stops. Dab low-temperature hot glue where each ear meets the base, keeping clear of the actuator and pins. No nuts or extra screws are needed.
- **Battery and wiring.** Use a protected 3.7 V single-cell pouch no larger than 75 × 22 × 8 mm including seals and protection board. An 802060 may fit. Route the leads through the center notch in the grip rib and up the back of the board to JP1 / BAT. The head cover cable clips have 2.70 mm openings. Insert wires individually and leave slack for cover removal. The plug need not pass through a clip. Battery replacement still requires opening the head cover and dealing with the switch wiring.
- **Power.** Verify the JP1 two-pin 1.25 mm plug and polarity against the [board schematic](https://www.lcdwiki.com/res/ES3C28P/2.8inch_ESP32-S3_Display_Schematic.pdf). Wire the switch in series with battery positive. **I connects the battery and allows USB-C charging. O disconnects the battery and stops charging. USB-C can still power the board.** Unplug USB as well to remove all power.

## Scope of verification

Both mounts share one parametric model. Both 3MF assemblies use the plain head cover and match the current `head.stl` mesh. Recheck clearances against your sensor before assembly. The checks below date from the original design. This revision has not been test-printed.

The five original STLs were each a single closed solid, checked against their 3MF meshes. Digital checks sampled 38 positions on each of eight insertion paths and found no significant intersections. The USB-C cutout was checked at 170 cross-sections and with a straight 12 × 6.5 mm plug envelope. Actual cable fit is not guaranteed.

CuraEngine test slicing used a 0.4 mm nozzle, 0.2 mm layers, four walls and 25% infill. The new chassis retained the four switch stops and actuator opening. The model checked the switch at center, against all four sides and in all four corners for insertion and travel. Physical fit is unverified.

The switch, board and battery are simplified shapes. Some components, plugs, solder joints and wire bends are omitted. During assembly, check P4 clearance near the switch, the bend at JP1, board or clip retention, screw engagement and adhesive strength. Before charging with the case closed, verify battery temperature protection and permitted charging conditions. Measure temperature rise during charging and reading drift from handling, the backlight and charging.
