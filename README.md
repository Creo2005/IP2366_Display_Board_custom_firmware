# IP2366 Display Board custom firmware

**English** | [Українська](README.uk.md)

Alternative firmware for the 1.47" display board (PUYA PY32F030K28) that sits on top of the 140 W IP2366 USB-C power bank / charger module.

![The firmware running on the board](images/photo-screen.jpg)

![Screens](images/screens-en.png)

> [!WARNING]
> **Defaults are 4S LiFePO4, 3.65 V per cell (14.6 V).** The display board writes these values into the power board at start-up.
> If your battery is different, set **Cells** and **Full voltage** before you connect it. A wrong cell count can overcharge the battery and cause a fire.

## Features

- New interface with three pages: Home, Details and a 30-minute Power graph
- English (default) and Ukrainian
- Time to full, time left, Ah per session, voltage per cell
- Battery settings are written to the IP2366, read back and checked. If the cell count, voltage or current was not accepted, charging is switched off and the error is shown
- Settings and the charge counter survive a power loss
- The screen turns off by timer in every state. It wakes on a button, a connected charger or device, or a fault
- Fault screen: input overvoltage, output overload, short circuit, charge timeout, overheating
- Optional Wi-Fi with an ESP-12F module: Home Assistant sensors and settings, display firmware updates over the air

## Status

Work in progress, use at your own risk.

| | |
|---|---|
| Display board | JTYJ-2366-TFT V1.3, 1.47", 320×172 |
| Power board | IP2366 revision D (the version **with** I²C) |
| Battery | 4S LiFePO4 |
| Checked on hardware | charging, discharging, settings, Wi-Fi, Home Assistant, over-the-air updates |
| Checked only in simulation | fault screens |
| Not checked | fan control, other cell counts, the 0.96" board |

The 0.96" board has a different screen, do not flash this firmware to it.

## Buttons

| Button | On the pages | In the menu |
|---|---|---|
| S1 (top) | previous page | up / increase |
| S2 (middle) | hold: open the menu | press: change / save, hold: back to Home without saving |
| S3 (bottom) | next page | down / decrease |

The first press on a dark screen only turns it on. The menu closes after 10 seconds without a press.

## Display board

![Display board with labelled connection points](images/board-en.jpg)

## Flashing

There are three ways to replace the factory firmware:

| Way | What you need | Tested |
|---|---|---|
| [Over the air](#over-the-air-with-an-esp-12f) | ESP-12F soldered to the board, Home Assistant | yes, starting from factory firmware 1.5 |
| [SWD programmer](#swd-programmer) | J-Link or another SWD programmer that supports the PY32F030x8 | yes, with a J-Link |
| [USB-TTL adapter](#usb-ttl-adapter-not-tested) | 3.3 V USB-TTL adapter | **no** |

Settings of the factory firmware are not carried over. After the first flash the display board uses 4S and 3.65 V per cell.

### Over the air, with an ESP-12F

If the ESP-12F is wired correctly, no programmer is needed, not even for the first flash. The ESP writes to the PY32 over its SWD pins, so it works no matter which firmware is on the display board.

1. Load the ESPHome configuration into the ESP-12F **before** soldering it in: see [Wi-Fi](#wi-fi-optional). This first load needs a USB-TTL adapter or an ESP programming board like this one:

   <img src="images/photo-esp-programmer.jpg" width="420" alt="ESP-12F in a programming board">

2. Solder the module to the display board and check that it is online in Home Assistant.
3. If your battery is not 4S LiFePO4, disconnect the charger and keep it disconnected until step 6 is done.
4. Turn on `Display update mode` in Home Assistant. It turns off by itself after 15 minutes.
5. On a PC with Python, save the factory firmware, then write the new one:
   ```
   python ota/puya_ota.py --host ESP_ADDRESS backup factory.bin
   python ota/puya_ota.py --host ESP_ADDRESS flash firmware/firmware.bin
   ```
6. Set **Cells**, **Full voltage** and **Charge current** with the buttons.

Later updates can be done from the Home Assistant page: [`ha/README.md`](ha/README.md). They keep your settings. If an update is interrupted, start it again: the ESP does not depend on the display firmware.

### SWD programmer

![J-Link wiring](images/wiring-jlink-en.jpg)

Pin 1 of a J-Link is a reference voltage input. Many copies also give 3.3 V there and power the board. A genuine J-Link does not: feed 3.3 V to the `3.3V` pad from another source.

1. Disconnect the battery and USB-C.
2. Connect the programmer to the pads on the display board: `3.3V`, `GND`, `DIO`, `CLK`.
   Do not power the board from the programmer and the battery at the same time.
3. Save a copy of the factory firmware (64 KB from `0x08000000`).
4. Write [`firmware.bin`](firmware/firmware.bin) to `0x08000000`.
5. With the battery still disconnected, power the board from the programmer and set **Cells**, **Full voltage** and **Charge current**.
   "Not written" is normal here: the power board is off. The values are saved and will be written when it wakes up.
6. Disconnect the programmer, then connect the battery.

### USB-TTL adapter (not tested)

> [!CAUTION]
> Nobody has tried this on this board yet. The steps come from the documentation of the chip and of the flashing tool. If you try it, please open an issue and tell how it went.

The PY32F030 has a factory UART bootloader. It uses PA14 and PA15, which are the `CLK` and `RXD` pads on this board.

| USB-TTL adapter (3.3 V logic) | Display board |
|---|---|
| RXD | `CLK` |
| TXD | `RXD` |
| 3.3V | `3.3V` |
| GND | `GND` |

The `TXD` pad is not used. **Never connect 5 V.** If an ESP module is soldered in, use the over-the-air way instead: it shares these pads.

This erases the whole chip, and the tool cannot save the factory firmware first. If you want a way back, make a copy with an SWD programmer.

1. Disconnect the battery and USB-C. Connect the adapter to the board, but not to the PC yet.
2. Connect `BOOT0` to `3.3V`, then plug the adapter into the PC. `BOOT0` can be released now.
3. Get [`puyaisp.py`](https://github.com/wagiminator/MCU-Flash-Tools) and install what it needs: `pip install pyserial hidapi tqdm`.
4. Run it without options. It should only find the chip and show its data:
   ```
   python puyaisp.py
   ```
5. If the chip was found, write the firmware:
   ```
   python puyaisp.py -f firmware/firmware.bin
   ```
6. Unplug the adapter, make sure `BOOT0` is free, and plug it in again. The display should start.
7. Set **Cells**, **Full voltage** and **Charge current**. "Not written" is normal while the power board is off.
8. Unplug the adapter, then connect the battery.

### If USB-C gives 0 V

After the battery has been disconnected, the IP2366 may keep its output off until it sees a charger once. The screen then shows "Output off". Connect a charger for a few seconds.

## Wi-Fi (optional)

One firmware works with and without the ESP module. Wired like this, the ESP can also [replace the factory firmware](#over-the-air-with-an-esp-12f) without a programmer.

![ESP-12F wiring](images/wiring-esp-en.jpg)

| ESP-12F | Display board |
|---|---|
| TX | `RXD` |
| RX | `TXD` |
| IO5 | `CLK` |
| IO4 | `DIO` |
| VCC | `3.3V` |
| GND | `GND` |
| EN | 10 kΩ to 3.3 V |
| IO15 | GND |

Add a 10–47 µF capacitor between VCC and GND close to the module, and keep the antenna clear of the board if you can. Insulate the module with Kapton tape.

How it looks when done (the violet wire is reserved for switching the ESP off later, this firmware does not use it):

![ESP-12F soldered to the display board](images/photo-esp.jpg)

The ESP runs ESPHome and is always on, which takes about 0.8 Ah per day from a 4S battery. Once it works, the display can be updated from Home Assistant: choose `firmware.bin` and press the update button. Settings are kept.

The cell count and full voltage can be changed only with the buttons, not over Wi-Fi.

1. Take [`esphome/ip2366-powerbank.yaml`](esphome/ip2366-powerbank.yaml) and fill in `secrets.yaml` (see [`secrets.example.yaml`](esphome/secrets.example.yaml)).
2. Install it on the ESP-12F before soldering the module in, then add the device to Home Assistant.
3. For updates from the Home Assistant page, install the integration and the card: [`ha/README.md`](ha/README.md).

The names in the ESPHome config, the update card and the script messages are in Ukrainian for now. The link between the boards is described in [`PROTOCOL.md`](esphome/PROTOCOL.md) (also in Ukrainian).

## Wake-up without a charger (optional)

After the battery is connected, the IP2366 normally sleeps until it sees a charger. A 1 kΩ resistor on the empty pads between `ENABLE` of the 6-pin connector and PA11 (pin 21) of the PY32 lets the display board wake it up. The place is marked in the [board photo](#display-board). Check the pads with a multimeter first.

## Building

`bash source/build.sh` on Linux or WSL, with `arm-none-eabi-gcc` and newlib installed. `bash source/build.sh test` runs the firmware against a simulated IP2366 and screen (needs `gcc`).
The result is in `/tmp/ip2366-build`, set `OUT` to change it. There is also a `platformio.ini`, but the PlatformIO build has not been checked.

| Folder | Contents |
|---|---|
| `firmware` | ready to flash files |
| `source` | firmware source code and tests |
| `design` | font generator, run it after changing texts in `screens.c` |
| `esphome` | ESP-12F configuration |
| `ha` | Home Assistant integration and card |
| `ota` | over-the-air flashing from a PC |

## Credits

- [TobiasPSP/ip2366_displayboard](https://github.com/TobiasPSP/ip2366_displayboard): the original source code this firmware is based on, and the board documentation at [done.land](https://done.land/components/power/powersupplies/battery/chargers/charge-discharge/ip2366/boards/displayboard/)
- [Exo 2](https://fonts.google.com/specimen/Exo+2) font, SIL Open Font License 1.1
- PY32F0xx HAL and CMSIS libraries, under their own licenses

The original source code was published without a license, so its terms of use are not defined.
