# IP2366 Display Board custom firmware

**English** | [Українська](README.uk.md)

Alternative firmware for the 1.47" display board (PUYA PY32F030K28) that sits on top of the 140 W IP2366 USB-C power bank / charger module.

![The firmware running on the board](images/photo-screen.jpg)

![Screens](images/screens-en.png)

> [!WARNING]
> **Defaults are 4S LiFePO4, 3.65 V per cell (14.6 V).** The display board writes these values into the power board at start-up.
> If your battery is different, set **Cells** and **Full voltage** before you connect it. A wrong cell count can overcharge the battery and cause a fire.

## Features

- New interface with four pages: Home, Details, a 30-minute Power graph and History
- History of charges, discharges and faults with a power graph for each, battery cycles and measured capacity. Needs an [extra memory chip](#history-optional)
- Faster screen: the processor runs at 48 MHz instead of 24, and the display bus at 24 MHz instead of 6
- English (default) and Ukrainian
- Time to full, time left, Ah per session, voltage per cell
- Battery settings are written to the IP2366, read back and checked. If the cell count, voltage or current was not accepted, charging is switched off and the error is shown
- A full LiFePO4 battery is left alone while the charger stays connected, [no recharging every minute](#recharging-a-full-battery)
- Settings and the charge counter survive a power loss
- The screen turns off by timer in every state. It wakes on a button, a connected charger or device, or a fault
- Fault screen: input overvoltage, output overload, short circuit, charge timeout, overheating
- Wi-Fi switches itself off to save the battery when nothing is connected, and comes back with any charger or a device. Press S2 twice to turn it on or off yourself
- Wi-Fi through an ESP-12F module: flashing and updates over the air, sensors and settings in Home Assistant

## Status

Work in progress, use at your own risk.

| | |
|---|---|
| Display board | JTYJ-2366-TFT V1.3, 1.47", 320×172 |
| Power board | IP2366 revision D (the version **with** I²C) |
| Battery | 4S LiFePO4 |
| Checked on hardware | charging, discharging, settings, Wi-Fi, Home Assistant, over-the-air updates, Wi-Fi power saving, history of charges and discharges, no recharging of a full battery, measuring the capacity, fan (start and stop temperature lowered for the test) |
| Checked only in simulation | fault screens and fault records |
| Not checked | other cell counts, the 0.96" board |

The 0.96" board has a different screen, do not flash this firmware to it.

## Buttons

| Button | On the pages | In the menu |
|---|---|---|
| S1 (top) | previous page | up / increase |
| S2 (middle) | press twice: Wi-Fi on or off; press once on the History page: open the list of records; hold: open the menu | press: change / save, hold: back to Home without saving |
| S3 (bottom) | next page | down / decrease |

The first press on a dark screen only turns it on. The menu closes after 10 seconds without a press.

## Display board

![Display board with labelled connection points](images/board-en.jpg)

## Flashing

There are three ways to replace the factory firmware:

| Way | What you need | Tested |
|---|---|---|
| [Over the air](#over-the-air-with-an-esp-12f) | ESP-12F soldered to the board, ESPHome, Home Assistant ([or a PC only](#without-home-assistant-not-tested)) | yes, with Home Assistant, starting from factory firmware 1.5 |
| [SWD programmer](#swd-programmer) | J-Link or another SWD programmer that supports the PY32F030x8 | yes, with a J-Link |
| [USB-TTL adapter](#usb-ttl-adapter-not-tested) | 3.3 V USB-TTL adapter | **no** |

Settings of the factory firmware are not carried over. After the first flash the display board uses 4S and 3.65 V per cell.

### Over the air, with an ESP-12F

The ESP-12F writes to the PY32 over its SWD pins, so no programmer is needed, not even for the first flash, and it does not matter which firmware is on the display board. It stays in the device: later it sends data to Home Assistant and installs updates.

> [!IMPORTANT]
> The ESP-12F alone is not enough. You need:
> - an **ESP-12F** module with [ESPHome](https://esphome.io) loaded into it;
> - **Home Assistant** with the ESPHome Device Builder app (add-on): it loads ESPHome into the module and has the switch that allows writing to the display board;
> - a **PC with Python** on the same network for the first flash. Later updates need only the Home Assistant page.
>
> No Home Assistant? See [below](#without-home-assistant-not-tested).

**1. Load ESPHome into the ESP-12F, before soldering it in**

Take [`esphome/ip2366-powerbank.yaml`](esphome/ip2366-powerbank.yaml) and fill in `secrets.yaml` (see [`secrets.example.yaml`](esphome/secrets.example.yaml)). This first load needs a USB-TTL adapter or an ESP programming board like this one:

<img src="images/photo-esp-programmer.jpg" width="420" alt="ESP-12F in a programming board">

**2. Solder the ESP-12F to the display board**

Disconnect the battery and USB-C first.

![ESP-12F wiring](images/wiring-esp-en.jpg)

| ESP-12F | Display board |
|---|---|
| TX | `RXD` |
| RX | `TXD` |
| IO5 | `CLK` |
| IO4 | `DIO` |
| VCC | `3.3V` |
| GND | `GND` |
| EN | 10 kΩ to 3.3 V, and a wire to the PF0 pad (optional, for [Wi-Fi power saving](#wi-fi-power-saving)) |
| IO15 | GND |

Add a 10–47 µF capacitor between VCC and GND close to the module. Insulate the module with Kapton tape and keep the antenna clear of the board if you can.

The PF0 pad is on the empty crystal place, see the [board photo](#display-board). How it looks when done (the violet wire goes from `EN` to PF0):

![ESP-12F soldered to the display board](images/photo-esp.jpg)

**3. Check the connection**

If your battery is not 4S LiFePO4, do not connect a charger until step 5 is done. Power the device up, add the ESP to Home Assistant and make sure it is online.

**4. Write the firmware**

Turn on `Display update mode` in Home Assistant. It turns off by itself after 15 minutes. On a PC with Python, save the factory firmware, then write the new one:

```
python ota/puya_ota.py --host ESP_ADDRESS backup factory.bin
python ota/puya_ota.py --host ESP_ADDRESS flash firmware/firmware.bin
```

If the update is interrupted, start it again: the ESP does not depend on the display firmware.

**5. Set your battery**

Set **Cells**, **Full voltage** and **Charge current** with the buttons.

Later updates can be done from the Home Assistant page: choose `firmware.bin` and press the update button. Install the integration and the card once: [`ha/README.md`](ha/README.md). Updates keep your settings.

#### Without Home Assistant (not tested)

The ESP can show its own web page with the same switch. This configuration compiles, but nobody has tried it on a device yet.

1. Install ESPHome on a PC: `pip install esphome`.
2. In [`esphome/ip2366-powerbank.yaml`](esphome/ip2366-powerbank.yaml), remove `# ` from the `web_server` lines, and add `web_password` to `secrets.yaml`.
3. Load it into the ESP-12F before soldering: `esphome run ip2366-powerbank.yaml`.
4. Solder the module as in step 2 above.
5. Open `http://ESP_ADDRESS` in a browser (user `admin`) and turn on `Display update mode`.
6. Continue from the commands in step 4 above. Updates are done the same way.

The web page also shows the data and settings listed under [Home Assistant](#home-assistant).

### SWD programmer

![J-Link wiring](images/wiring-jlink-en.jpg)

Pin 1 of a J-Link is a reference voltage input. Many copies also give 3.3 V there and power the board. A genuine J-Link does not: feed 3.3 V to the `3.3V` pad from another source.

A 4-pin connector soldered to the SWD pads makes it easy to plug the J-Link in. Left to right: `GND`, `CLK`, `DIO`, `3.3V`.

![4-pin connector for the J-Link on the SWD pads](images/photo-swd.jpg)

The J-Link connected. Wires in this photo: black `GND`, blue `CLK`, yellow `DIO`, red `3.3V`. For the pin numbers on the J-Link, follow the diagram above.

![J-Link connected to the display board](images/photo-jlink.jpg)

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

## Home Assistant

With the [ESP-12F soldered in](#over-the-air-with-an-esp-12f), the device appears in Home Assistant through the ESPHome integration.

**Data**

| Group | Entities |
|---|---|
| Battery | level, voltage, current, power, temperature, remaining Ah, capacity, cells, full voltage per cell, full or not |
| USB-C | voltage, current, power, protocol (5 V, QC, PD) |
| Current session | time, Ah, Wh |
| State | mode (charging, discharging, idle), charge stage, fault, problem |
| Board | board temperature, link with the display, Wi-Fi signal, IP address |

**Settings and controls**

| Group | Entities |
|---|---|
| Charging | charging allowed, charge current, trickle current, stop current, recharge below, power limit |
| Output | USB-C output on/off, USB-C mode (in, out, both), discharge down to |
| Battery | capacity, percent source, battery heat guard |
| Screen | language, brightness, screen off time, rotation |
| Cooling | fan start and stop temperature, board temperature offset |
| Service | display update mode, restart of the Wi-Fi module |

The cell count and full voltage are shown but can be changed only with the buttons, because a mistake there is dangerous. `Charging allowed` is not saved: after the display restarts, charging is allowed again.

### Wi-Fi power saving

An ESP that is always on takes about 0.8 Ah per day from a 4S battery, so the display board switches it off when it is not needed. This needs the wire from `EN` to the PF0 pad. Without the wire the ESP stays on.

**Press S2 twice on any page to turn Wi-Fi on, and twice again to turn it off.** The Wi-Fi icon appears or disappears at once: gray means that the ESP is on, teal that Home Assistant is connected.

By default (**Wi-Fi: Auto** in the menu) it also works by itself:

| Wi-Fi is on | How long |
|---|---|
| A charger (also a plain 5 V one) or a device is connected | all the time, and 2 minutes after it is disconnected |
| S2 pressed twice | 10 minutes, if nothing is connected |
| The display board has just started or was updated | 10 minutes |

If you turn it off while a charger or a device is connected, it stays off until the next connection or until you press S2 twice again. The other values in the menu are On (all the time) and Off (only S2 pressed twice turns it on, for 10 minutes).

While Wi-Fi is off, the device is unavailable in Home Assistant. **Before an update, connect a charger or turn Wi-Fi on with S2.**

The entity names are in English. The update card, the script messages and the comments in the ESPHome config are in Ukrainian for now. The link between the boards is described in [`PROTOCOL.md`](esphome/PROTOCOL.md) (also in Ukrainian).

If you flash the board with an SWD programmer, the same firmware works without the ESP, just without Wi-Fi.

## Fan (optional)

The board has two pads for a 5 V fan. They are next to the small coil marked 6R8.

- **Plus (red)** goes to the square pad, **minus (black)** to the round one.
- The fan starts at 60 °C and stops at 50 °C. Both temperatures can be changed in the menu or in Home Assistant.
- While it runs, a small fan turns in the top right corner of the screen.

Tested with a 50×50×10 mm fan, 5 V, 0.22 A: 4.83 V at the fan, the 5 V converter stayed below 40 °C (no charging, room temperature).

## History (optional)

The board has an empty place for an 8-pin SPI flash chip, on the right in the [board photo](#display-board). The white dot marks pin 1. With a W25Q128 (16 MB, 3.3 V) soldered there, the display board keeps a history:

- the **History** page shows battery cycles, the measured capacity and the latest records;
- S2 opens the list of records, S1 and S3 move through it, S2 again opens a record with its power graph. Hold S2 to go back to Home;
- a charge or discharge is recorded with its time, Ah, Wh and the reason it ended, a fault with the 5 minutes before it;
- there is room for about 4000 records and 500 hours of measurements, then the oldest ones are overwritten.

The capacity is measured on a full discharge: charge until the display says Charged, then discharge until the output switches off by itself. Do not update the firmware in between. A charge is not used for this, it always takes more than the battery gives back. For the same reason the display shows no more than 99 % until the charge is complete. The date comes from Home Assistant through the ESP-12F. Without it records have no date.

> [!WARNING]
> **The first start erases the whole memory chip.** If it was used before, save what you need from it first. This takes up to 3 minutes, and the display works meanwhile.

Without the chip everything else works as usual. Only the W25Q128FV has been tried. Its wide package (208 mil) did not fit the pads well and the pins had to be bent, so a narrow one (SOIC-8, 150 mil) should fit better. The firmware also accepts chips from 1 to 8 MB with the same commands, with less room for measurements.

## Recharging a full battery

After a full charge, the voltage of a LiFePO4 battery falls below the recharge level of the IP2366 within a minute. With the charger left connected, the chip then started a short charge every 15 to 55 seconds, again and again.

Now, when a LiFePO4 battery is full, the firmware tells the chip not to recharge. Charging is allowed again when:

- the charger is disconnected;
- the voltage falls below 3.30 V per cell;
- 24 hours have passed.

So the **Recharge below** setting has almost no effect with LiFePO4 (full voltage below 3.88 V per cell). With Li-ion it works as before.

## Wake-up without a charger (optional)

After the battery is connected, the IP2366 normally sleeps until it sees a charger, and the factory firmware shows a screen asking to plug in USB-C. A 1 kΩ resistor on the empty pads between `ENABLE` of the 6-pin connector and PA11 (pin 21) of the PY32 lets the display board wake it up. The place is marked in the [board photo](#display-board). Check the pads with a multimeter first.

## Building

`bash source/build.sh` on Linux or WSL, with `arm-none-eabi-gcc` and newlib installed. `bash source/build.sh test` runs the firmware against a simulated IP2366 and screen (needs `gcc`).
GitHub Actions runs the tests and the build after every change of the source. The files are attached to the run on the Actions page. A tag that matches the firmware version, such as `v0.4.4`, also creates a release.

The result of a local build is in `/tmp/ip2366-build`, set `OUT` to change it. There is also a `platformio.ini`, but the PlatformIO build has not been checked.

| Folder | Contents |
|---|---|
| `firmware` | ready to flash files |
| `source` | firmware source code and tests |
| `design` | font generator, run it after changing texts in `screens.c` |
| `esphome` | ESP-12F configuration |
| `ha` | Home Assistant integration and card |
| `ota` | over-the-air flashing from a PC |

## Credits

### A big thank you to Tobias!

This project exists thanks to **Tobias** ([TobiasPSP](https://github.com/TobiasPSP)) and the [done.land](https://done.land) site: the [original source code](https://github.com/TobiasPSP/ip2366_displayboard) this firmware is based on comes from Tobias, and the site describes these boards in detail:

- [IP2366 Power Management IC](https://done.land/components/power/powersupplies/battery/chargers/charge-discharge/ip2366/): the chip and its configuration
- [IP2366 Display Board](https://done.land/components/power/powersupplies/battery/chargers/charge-discharge/ip2366/boards/displayboard/): this display board
- [Programmable Charger](https://done.land/components/power/powersupplies/battery/chargers/charge-discharge/ip2366/boards/displayboard/programmablecharger/): a charger built with it

### Also used

- [Exo 2](https://fonts.google.com/specimen/Exo+2) font, SIL Open Font License 1.1
- PY32F0xx HAL and CMSIS libraries, under their own licenses

The original source code was published without a license, so its terms of use are not defined.
