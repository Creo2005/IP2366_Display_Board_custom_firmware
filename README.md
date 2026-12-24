# IP2366 Display Board custom firmware

**English** | [Українська](README.uk.md)

Alternative firmware for the 1.47" display board (PUYA PY32F030K28) that sits on top of the 140 W IP2366 USB-C power bank / charger module.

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

## Flashing

1. Disconnect the battery and USB-C.
2. Connect an SWD programmer to the pads on the display board: `3.3V`, `GND`, `DIO`, `CLK`.
   Do not power the board from the programmer and the battery at the same time.
3. Save a copy of the original firmware (64 KB from `0x08000000`).
4. Write [`firmware.bin`](firmware/firmware.bin) to `0x08000000`.
5. With the battery still disconnected, power the board from the programmer and set **Cells**, **Full voltage** and **Charge current**.
   "Not written" is normal here: the power board is off. The values are saved and will be written when it wakes up.
6. Disconnect the programmer, then connect the battery.

Settings of the factory firmware are not carried over.

The PY32F030 also has a built-in UART bootloader (`BOOT0` pad), so a USB-TTL adapter may be enough. This has not been tested on this board yet.

### If USB-C gives 0 V

After the battery has been disconnected, the IP2366 may keep its output off until it sees a charger once. The screen then shows "Output off". Connect a charger for a few seconds.

## Wi-Fi (optional)

One firmware works with and without the ESP module.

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

Add a 10–47 µF capacitor between VCC and GND close to the module, and keep the antenna clear of the board.

The ESP runs ESPHome and is always on, which takes about 0.8 Ah per day from a 4S battery. Once it works, the display can be updated from Home Assistant: choose `firmware.bin` and press the update button. Settings are kept.

The cell count and full voltage can be changed only with the buttons, not over Wi-Fi.

1. Take [`esphome/ip2366-powerbank.yaml`](esphome/ip2366-powerbank.yaml) and fill in `secrets.yaml` (see [`secrets.example.yaml`](esphome/secrets.example.yaml)).
2. Install it on the ESP-12F and add the device to Home Assistant.
3. For updates from the Home Assistant page, install the integration and the card: [`ha/README.md`](ha/README.md).
   Without Home Assistant: turn on `Display update mode` and run `python ota/puya_ota.py --host ESP_ADDRESS flash firmware/firmware.bin`.

The names in the ESPHome config, the update card and the script messages are in Ukrainian for now. The link between the boards is described in [`PROTOCOL.md`](esphome/PROTOCOL.md) (also in Ukrainian).

## Wake-up without a charger (optional)

After the battery is connected, the IP2366 normally sleeps until it sees a charger. A 1 kΩ resistor on the empty pads between `ENABLE` of the 6-pin connector and PA11 (pin 21) of the PY32 lets the display board wake it up. Check the pads with a multimeter first.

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
