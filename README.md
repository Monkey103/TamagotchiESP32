# ArduinoGotchi - A real Tamagotchi emulator for ESP32

## Synopsis

**ArduinoGotchi** is a real [Tamagotchi P1](https://tamagotchi.fandom.com/wiki/Tamagotchi_(1996_Pet)) emulator running in Arduino UNO hardware. The emulation core is based on [TamaLib](https://github.com/jcrona/tamalib) with intensive optimization to make it fit into UNO's hardware that only comes with 32K Flash 2K RAM.

![Tamagotchi P1 Actual Devices](images/TamaP1_devices.jpg)


## Digimon V-Pet Ver. 3

This version runs the ROM of the 1997 Digimon V-Pet Ver. 3 (Epson E0C6S48) instead of the Tamagotchi P1 one.

* The CPU core (`cpu.c`, `cpu.h`, `hal.h`) comes from upstream [TamaLIB](https://github.com/jcrona/tamalib), with the one-shot buzzer, the clock timer reset and the idle state of the link prong added.
* `hw.c` holds the wiring of the Digimon LCD, which was checked against [this disassembly](https://github.com/willmcginnis/digimon-vpet-1997-disassembly).
* The ROM is not included. Before building, generate `src/rom.h` from your own 16384 byte dump: `python tools/bin2rom.py digimonv3.bin src/rom.h` (from `firmware/Tamagotchi32`).
* The Japanese labels (status titles, age and weight units, feeding and light menus) are shown in English. The ROM is not modified, the labels are replaced when the screen is drawn, see `src/english.h`. Remove `-D ENGLISH_LABELS` from the `build_flags` to get the original ones.
* Battles through the link prong are not supported.
* States saved by the Tamagotchi firmware are ignored, a new egg is started.

## Improvements

The repo adds a few improvements over the original repo [anabolyc/Tamagotchi](https://github.com/anabolyc/Tamagotchi):

* added `ESP32` platform
* added experimental deepsleep feature for `ESP32` and `ESP8266`
* flexible button configuration
* added support for ESP32-C3 boards with an on-board 0.42" OLED

## Build


### Firmware

First, install Visual Code and the PlatformIO plugin.
Open the `firmware/Tamagotchi32` folder as `Workspace-Folder`

Open the Platformio by clicking on the Icon on the left sidebar.
Select your desired plattform:

* esp8266
* esp32
* esp32c3_oled042 (default)


and use the `build` task to build for the selected platform. Next run `Upload` or `Upload and Monitor` to upload the firmware to the connected board.

### Circuit Diagram

| FROM ESP32    | TO COMPONENT                     |
|---------------|----------------------------------|
| 3v3           | VDD (DISPLAY, PULL-UP RESISTORS) |
| GND           | GND (DISPLAY, BUZZER, BUTTONS)   |
| G22           | SCL (DISPLAY)                    |
| G21           | SDA (DISPLAY)                    |
| G15           | BUZZER                           |
| G23, G18, G19 | BUTTONS                          |

![Circuit Diagram](hardware/TamagotchiESP32_schematic_Steckplatine.png)

#### NOTE

The firmware supports the `ESP8266` platform too, please connect the `RST` and `D0` pin to enable the deepsleep feature.


### ESP32-C3 with on-board 0.42" OLED

The `esp32c3_oled042` environment targets the small ESP32-C3 boards with a built-in 72x40 `SSD1306` display. Only the buttons and, optionally, a buzzer have to be connected:

| FROM ESP32-C3 | TO COMPONENT                          |
|---------------|---------------------------------------|
| GPIO0         | LEFT BUTTON (other side to GND)       |
| GPIO1         | MIDDLE BUTTON (other side to GND)     |
| GPIO3         | RIGHT BUTTON (other side to GND)      |
| GPIO10        | [OPTIONAL] PASSIVE BUZZER             |
| GPIO5, GPIO6  | SDA, SCL (ON-BOARD DISPLAY, reserved) |

The internal pull-ups are used, so no resistors are needed for the buttons.

![Simulated screens](images/esp32c3_oled042_screens.png)

* The emulation runs at the speed of the original device.
* The state is saved every 2 minutes. The pet does not age while the board is powered off.
* The selected icon is shown inverted, the attention icon only appears while the pet is calling.
* Add `-D OLED_ROTATE_180` to the `build_flags` to turn the display upside down.
* Deepsleep is not enabled for this board.

The buttons can also be operated over the USB serial port (115200 baud), by sending these characters:

| BUTTON | PRESS | RELEASE |
|--------|-------|---------|
| LEFT   | `1`   | `2`     |
| MIDDLE | `3`   | `4`     |
| RIGHT  | `5`   | `6`     |

### Case

The case can be found here [CASE](https://www.thingiverse.com/thing:2374552)
A additional case spacer can be found in the `hardware/stl` folder
### Example build

For the example build the following parts were used:

* ESP32 Devboard
* 0.96" OLED Display `SSD1306 I2C 128x64`
* 3x Buttons (e.g. `Keyestudio Digital Push Button`, resistors already included)
* [OPTIONAL] 3x 10k pull-up resistors
* 1s USB-C lipo charging board (e.g. `DFRobot DFR0668`)
* 1s 3.7v 220mAh LIPO with protection board (e.g. `XZD-2004`)
* StepUp converter (e.g. `MT3608`, better `TPS63020`)
* Buzzer (e.g. `KY-006`)

![opened case](images/IMG_7096.JPG)



## Game notes

- Left is A, middle is B and right is C.
- To start, press B on the egg, set the hour with A and the minutes with B, then confirm with C. Press B to go back to the egg, it hatches about 5 minutes later.
- A moves through the icons, B selects and C goes back.
- Holding A while powering on starts the factory test of the original device, if there is no saved state.
- A long click on "middle" button for 5 seconds, will reset memory back to egg state (10 seconds on `esp32c3_oled042`)
- A long click on "left" button for 5 seconds, will enter the deepsleep mode for 10 minutes (not on `esp32c3_oled042`)





### License
The base project ArduinoGotchi is distributed under the GPLv2 license. See the LICENSE file for more information.
