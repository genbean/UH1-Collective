# Heli Collective

A 3D-printed, desk-mounted collective for helicopter flight simulators, modelled on the UH-1 "Huey". It plugs into a PC by USB and shows up as an ordinary game controller, so any sim can use it.

**Complete:** built, and every switch and axis works.

![The collective at the bottom of its travel](docs/HeliCollective_0deg.png)

- **Base:** a 25 mm carbon tube on a printed pivot with two ball bearings. A gas strut balances the head, a knob sets the friction, and the lever travels 32°, about as far at the hand as a real Huey's.
- **Head:** the Huey's switch box: GOV RPM, landing light and search light toggles, the SEARCH CONT 8-way hat, STOP REL and the starter trigger. Under it, a twist-grip throttle turns 181° between idle and full-open stops.
- **Sensors:** two AS5600 magnetic angle sensors, one on the lever and one on the throttle. There are no potentiometers to wear out.
- **Electronics and software:** the HeliSR board, carrying a Pro Micro, sits in the head. HeliSR Configurator, a Windows app, flashes it, maps the switches to game buttons and calibrates the axes. Both are based on FreeJoy.

**See it:** [wiring guide](https://htmlpreview.github.io/?https://github.com/genbean/UH1-Collective/blob/main/docs/wiring_guide.html) · exploded views of [the base](https://htmlpreview.github.io/?https://github.com/genbean/UH1-Collective/blob/main/Base/renders/rev4_exploded.html), [its lever](https://htmlpreview.github.io/?https://github.com/genbean/UH1-Collective/blob/main/Base/renders/rev4_lever_exploded.html), [the head](https://htmlpreview.github.io/?https://github.com/genbean/UH1-Collective/blob/main/Head/renders/HueyHeadR5_Exploded.html) and [the head from behind](https://htmlpreview.github.io/?https://github.com/genbean/UH1-Collective/blob/main/Head/renders/HueyHeadR5_Exploded_Rear.html) (point at a part to name it) · [side view](docs/HeliCollective_side.png) · [at the 32° stop](docs/HeliCollective_32deg.png) · [3D model](docs/HeliCollective_Assembly.glb) (Windows 3D Viewer or any glTF viewer).

## What's where

| Folder | What's in it |
|---|---|
| [`Base/`](Base/README.md) | The pivot base: STLs, fit-test coupons, assembly, screws, balance and brake. |
| [`Head/`](Head/README.md) | The switch box, throttle grip, trigger and SEARCH CONT hat: STLs, assembly and wiring of the switches. |
| [`PCB/HeliSR/`](PCB/HeliSR/README.md) | The main board: Gerbers, parts, assembly order and pinouts. |
| [`PCB/AS5600/`](PCB/AS5600/README.md) | The angle sensor board (two needed): Gerbers and assembly. |
| [`PCB/SearchHat/`](PCB/SearchHat/README.md) | The SEARCH CONT hat's board: Gerbers, pinout and assembly. |
| [`Software/`](Software/README.md) | HeliSR firmware and HeliSR Configurator, their guides and the UH-1 profile. Download the installer from [Releases](https://github.com/genbean/UH1-Collective/releases). |
| [`BOM/`](BOM) | [`Heli_Collective_BOM.xlsx`](BOM/Heli_Collective_BOM.xlsx): every part to buy, with part numbers, sellers, quantities and prices, and the list of printed parts. |
| [`docs/`](docs) | The wiring guide and the pictures and 3D model of the whole collective. |

Each folder's README covers printing, parts, assembly and how to rebuild its files. The STLs are ready to print; you need Python only to change the CAD.

## What you need

The [BOM](BOM/Heli_Collective_BOM.xlsx) has the full list. In short:

- **PCBs:** HeliSR, two AS5600 boards and the SearchHat, from the Gerber zips in [`PCB/`](PCB) (all 2-layer), and their parts from Mouser and Digi-Key.
- **A 5 V / 16 MHz Pro Micro** (ATmega32U4). The 3.3 V / 8 MHz version isn't supported.
- **Switches:** four APEM toggles, a Same Sky PB4 push button, a TE 6 × 6 mm tact switch and an ALPS RKJXM1015004 8-way stick.
- **Base hardware:** two 6808-2RS bearings, a 6 in 45 N gas strut and a 25 × 23 × 500 mm carbon tube.
- **Cables:** JST SR 1.0 mm jumpers, a 4-core ribbon and a USB-A to USB-C cable.
- **Screws:** all from MonsterBolts, about $23.
- **Tools:** M2–M5 taps, 4 mm and 5.2 mm drills, a soldering iron for 1.0 mm pitch SMD parts, grease, CA glue, hot glue and blue thread-locker.
- **Printer:** an FDM printer with 180 mm of build height, and a second filament for the white panel labels.
- **PC:** 64-bit Windows 10 or 11 to set the board up. After that it's a standard USB game controller.

## Build order

1. **Order the parts** from the [BOM](BOM/Heli_Collective_BOM.xlsx), and the PCBs from the Gerbers.
2. **Print the fit-test coupons** with the filament and settings you'll use, and try your bearings, tube, sensor boards and dowels in them: [the base's](Base/README.md#fit-test-coupons) and [the head's](Head/README.md#printing). If a fit is off, change its setting and rebuild the STLs.
3. **Build the HeliSR board** ([assembly order](PCB/HeliSR/README.md#assembly-order)) and fit the Pro Micro.
4. **Flash and test it** with HeliSR Configurator ([quick start](Software/docs/quick-start.md)). Check every input before it goes into the head.
5. **Build the two AS5600 boards** ([assembly](PCB/AS5600/README.md#assembly)) and the base sensor's lead.
6. **Print and assemble the base** ([assembly](Base/README.md#assembly)).
7. **Print and assemble the head** ([assembly](Head/README.md#assembly)). The [wiring guide](https://htmlpreview.github.io/?https://github.com/genbean/UH1-Collective/blob/main/docs/wiring_guide.html) shows where every wire goes.
8. **Set the AS5600s' ranges** in HeliSR Configurator ([AS5600 guide](Software/docs/as5600.md#setting-the-start-and-stop)): the collective on AX1, the throttle on AX4.
9. **Balance it and set the friction** ([balance](Base/README.md#balance), [brake](Base/README.md#brake)).
10. **Load the UH-1 profile**, calibrate the axes and bind the buttons in your sim ([profiles](Software/docs/profiles.md#uh-1-collective-helisr-head)).

## Credits and licence

- This repository is under the **GNU General Public License v3.0** ([LICENSE](LICENSE)), except where a folder says otherwise.
- **The software in `Software/`** is under the **GNU GPL v3 or later**. It is a modified version of [FreeJoy](https://github.com/FreeJoy-Team/FreeJoy) and [FreeJoyConfiguratorQt](https://github.com/FreeJoy-Team/FreeJoyConfiguratorQt) by the FreeJoy team, ported to the Pro Micro, and isn't made or supported by them. [`Software/NOTICE.md`](Software/NOTICE.md) lists the changes and the third-party components.
- **The original collective: Gazmac52.** This project grew out of [DIY Helicopter Collective Hall Effect](https://www.thingiverse.com/thing:5226353) by **Gazmac52** on Thingiverse, the "MkII" in this project's file names, licensed under [Creative Commons Attribution 4.0](https://creativecommons.org/licenses/by/4.0/). The head's throttle grip is built from its grip, modified (`Head/source/MkII-Grip-bore-relieved-25mm.stl`), the HeliSR board reads its switches through 74HC165 shift registers as Gazmac52's board does, and the head and base are modelled in the MkII's coordinate frames.
- **hotpretzel.** The head's faux throttle friction knob is measured off the friction knob in [UH-1 Huey Helicopter Collective](https://www.thingiverse.com/thing:4284120) by **hotpretzel** on Thingiverse, licensed under [Creative Commons Attribution-NonCommercial](https://creativecommons.org/licenses/by-nc/4.0/). So the knob, and the head body that carries it (`HueyHeadR5-Body.stl` and the script's `friction_knob()`), are for **non-commercial use only**, whatever the licence of the folder they're in.
- **Font:** the panels' labels are cut from **Routed Gothic Narrow** by Darren Embry ([webonastick.com/routed-gothic](https://webonastick.com/routed-gothic/)), a digitized Leroy lettering template. It's bundled in [`Head/fonts/routed-gothic/`](Head/fonts/routed-gothic) under the [SIL Open Font License 1.1](Head/fonts/routed-gothic/LICENSE.md).
- **The real UH-1's dimensions:** **Kornskydiver**'s caliper photos of a real UH-1 head (2017) and **dcval**'s scaled drawing of its panels (2025), from the ED Forums thread [Huey Collective Measurements](https://forum.dcs.world/topic/152333-huey-collective-measurements/). Copies are in [`Head/reference/`](Head/reference/README.md), with credit; they belong to their authors and aren't covered by this repository's licence.
