# FuelDeck

A head-unit app for the 2020+ Toyota GR Supra that tells you, at the pump, exactly how many gallons of E85 and 91 octane to add to hit a target ethanol blend. It reads fuel level and the DME's ethanol reading live over the car's diagnostic bus and does the mix math on screen, so you stop juggling a fuel-level app, a calculator, and the dash E85 indicator.

![FuelDeck on a GR Supra iDrive](docs/screenshot.jpg)

The main screen shows the gallons of E85 and 91 to add, the current target (E30 / E40 / E50), and a strip with in-tank gallons, current ethanol, fuel level, and the resulting ethanol after the fill. A settings menu adjusts the pump's actual E85 percentage, your 91 octane's ethanol content, and the tank size.

## Compatibility (read this first)

This has only been tested on **one car**: a 2020+ GR Supra (A90) with an NBT-evo head unit at 1280 x 480, running a bootmod3 CustomROM with the BM3 flex fuel kit.

- The ethanol reading uses a **bootmod3-tune-specific DME memory address**. On a different tune, a different car, or even a different ROM version, it will read the wrong value or nothing. See [Adapting it to your car](#adapting-it-to-your-car).
- The installer checks your head unit's firmware fingerprint against known-good profiles and **refuses to install on firmware it doesn't recognize**. Only the Supra profile is confirmed. This is a safety feature, not a bug.
- Flashing a head unit carries real risk. During development this car took a partial factory reset (lost Bluetooth pairings and app entries) after running several of these apps at once. Do everything parked, and be prepared to recover.

If you are not on a Supra with the BM3 flex kit, this most likely will not work for you as-is.

## Install

1. Download the installer for your OS from the [Releases](../../releases) page (macOS universal, or Windows x64 / arm64).
2. Park the car, wake iDrive, and connect the computer to the car. A wired ENET (OBD) adapter works, and so does the BM3 Wi-Fi adapter, join its Wi-Fi and leave the installer's **Adapter** dropdown on **Wired ENET** (the wired path works fine over the BM3 adapter; you do not need the MHD Wi-Fi option).
3. Enable temporary SSH with the [Bavarian SSH Client](https://ssh.bavarian-aa.uk/). Temporary SSH ends when the head unit reboots.
4. Open the installer. On macOS it is ad-hoc signed, not notarized, so the first launch needs right-click then Open. It opens a page in your browser.
5. Enter the diagnostic gateway IP. The Bavarian client prints it (the line that names the car's gateway). On the BM3 Wi-Fi adapter it's something like `192.168.0.x` (this car's was `192.168.0.18`); on a wired OBD-ENET cable it's usually a `169.254.x.x` link-local. Leave the head unit field blank to auto-discover, or enter the head unit IP (Bavarian prints that too) if discovery comes up empty.
6. Choose **Check compatibility**, confirm the SSH fingerprint, and if the framework matches, choose **Install**.
7. Restart iDrive while parked. FuelDeck appears under **My Vehicle**. See [Using it](#using-it) to reach the target and settings.

To update, run the installer again and Install over the existing copy. To remove it, set Operation to **Uninstall**.

The diagnostic side is read-only. FuelDeck never writes to any ECU; it only reads fuel level and ethanol.

## Using it

FuelDeck appears under **My Vehicle**. The main screen shows the gallons of E85 and 91 to add for your target blend.

The target (E30 / E40 / E50) and the settings are not on the screen. They sit behind the iDrive **Options** button. With FuelDeck open, press **Options** on the iDrive controller to bring up the menu where you set the target and adjust the pump's actual E85 percentage, your 91 octane's ethanol content, and the tank size. Custom iDrive apps put their controls here instead of on screen, which is easy to miss if you have not used one before.

## Adapting it to your car

Values you will likely need to change:

- **Ethanol source**: `native/src/workers/fuel_deck_worker.c`, `read_ethanol()`. It reads the DME's filtered ethanol from memory address `0x60038096` (the value bootmod3 displays), with the `2C 88 01` monitor as a fallback. That address is specific to this car's tune and ROM.
- **Diagnostic gateway IP**: entered in the installer at install time and written to `gateway-ip.txt`; the on-car worker reads it from there.
- **Tank size, pump E85 %, 91 octane ethanol %, blend targets**: adjustable in the app's settings on the head unit; defaults are in `native/src/plugins/fuel_deck.cpp`.
- **Firmware profile**: the installer gates on the fingerprints in `tools/installer/installer-profiles.json`.

## Building from source

Only the on-car payload needs the awkward toolchain. If you just want to install, use the prebuilt binary from Releases; you do not need any of this.

Step 1 needs **QNX SDP 6.5 with GCC 4.4.2** (`qcc`), which is not available from a package manager and cannot be built in CI. That is why the compiled payload ships prebuilt in each release. Steps 2 to 4 are plain Python and Go.

```
native/build-fueldeck.sh      # 1. compile libFuelDeck.so, the worker, and gaugedeck-fileops (QNX/qcc)
python3 tools/make_fueldeck.py # 2. generate the layout (FuelDeck.xml) and artwork (digit tiles, background)
tools/installer/stage.sh       # 3. stage the payload into the installer's embedded payload/
cd tools/installer && go build # 4. build the desktop installer (standard Go; embeds the payload)
```

Build outputs (`native/out/`, `native/frameworks/`, `tools/installer/payload/`) are generated and gitignored; the prebuilt installers go on the Releases page, not in the source tree.

## Credit

Built on [inotbarnacle's ID6_apps_prerelease](https://github.com/inotbarnacle/ID6_apps_prerelease). The desktop installer, the QNX build and framework-stub system, the RHMI app scaffolding, the shared diagnostic code under `native/src/common`, and the head-unit safety gating all come from that project. FuelDeck adds the fuel/ethanol blend logic, the plugin and worker, and the layout generator.

## Disclaimer

FuelDeck is provided as is, with no warranty of any kind, and you use and install it entirely at your own risk.

Installing it enables SSH on the head unit and writes files to it, and flashing a head unit can go wrong.

The fill amounts it shows are estimates and may be wrong. They rely on the pump percentage, 91 octane percentage, and tank size you enter, and on a live reading that can be inaccurate, out of date, or corrupted by a glitch, so the actual blend may come out higher or lower than the figure on screen. The author does not warrant that these numbers are correct and accepts no responsibility for an over-rich ethanol blend, a lean or fuel-starved condition, or any resulting damage to your engine, fuel pump, injectors, lines, or tune. Whether the resulting blend is safe for your setup is for you to verify and your responsibility alone.

The author is not responsible for any damage, data loss, or other problems that result from using or installing FuelDeck, or from acting on the numbers it shows, including to your head unit, vehicle, engine, fuel system, ECU, tune, settings, or data. If you are not prepared to recover a head unit yourself, do not install it.
