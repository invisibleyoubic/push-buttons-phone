# Stage 5: testing, fixes and porting

See [architecture.md](architecture.md) for the general rules.

## Goal

The phone works reliably as a whole: all features together, for days, in
real-life situations. Afterwards, maybe move the firmware to other boards or
components (ESP32, a colour display, another modem).

## Steps

1. General testing of all features together.
2. Fixing what testing finds.
3. Optional: porting to other boards or components.


## 1. Testing

### 1.1 Test the real-life scenarios

Write a checklist of scenarios and go through it before every "release":

- incoming call while reading an SMS, while playing music, while the display is
  asleep;
- SMS arrives during a call;
- no SIM, wrong PIN, no network, network lost and found again;
- SD card removed while playing music, card full;
- the phone works for 24 hours without a reset (soak test);
- low battery, power cut while saving a contact.

### 1.2 Test what you can on the PC (unit tests)

Pure logic does not need hardware: the AT line parser, SMS decoding (UCS2 ->
UTF-8), the call state machine, CSV parsing for contacts, UI navigation logic.
Thanks to the layers (architecture, chapter 3), these modules compile on Linux.
Test frameworks for C: Unity (with Ceedling), CppUTest, or a minimal
self-written one. A test feeds input ("RING", "+CLIP: ...") and checks the
output (the call state is INCOMING, the right UI event was sent). Hundreds of
such tests run in a second, after every change.

### 1.3 Test on the device automatically (HIL)

Hardware-In-the-Loop: a Python script on the PC talks to the phone over the
console UART. It "presses" keys (the console key mode from stage 1), reads the
log lines and checks them. For example: press RIGHT 3 times, OK, and expect the
log line "push music". The same script can control the modem simulator from
stage 2. Professional teams run such tests every night on real hardware.

### 1.4 Fault injection

Break things on purpose and check that the phone survives: unplug displays,
the modem or the SD card at random moments, send garbage over UART, make the
modem stop answering. Every case must end with a log message and a working
phone, never with a freeze.

### 1.5 Tools that find bugs for you

- **Static analysis:** cppcheck, clang-tidy, `gcc -fanalyzer`. They find NULL
  dereferences, buffer overruns and uninitialized variables without running the
  code.
- **Runtime checks:** stack high-water marks, minimum free heap, driver error
  counters (all already in the console from stage 1).
- **Continuous integration (CI):** GitHub Actions builds the firmware and runs
  the PC unit tests on every push. A broken build is noticed in minutes, not
  weeks.

### 1.6 Watchdog and crash reports

Enable the independent watchdog with the "all tasks checked in" pattern
(architecture, 8.6). Combine it with the reset reason and the crash log that
survives a reset (stage 1, logging practices). Then even a rare freeze in the
field leaves a trace: "watchdog reset, the modem task did not check in, last
log lines: ...".

### 1.7 Versions

Put the firmware version (for example from `git describe`) into the build and
show it on the System screen and in the first boot log line. Every bug report
then says exactly which code it is about.


## 2. Power and battery (if the phone becomes portable)

- Li-ion cell + charger module (for example TP4056 with protection) + a supply
  for 3.3 V; the modem runs directly from the cell.
- Battery level: measure the cell voltage with the ADC through a resistor
  divider, show it in the status bar.
- Saving power: tickless idle and STOP mode on the STM32, display sleep (stage
  1), modem sleep mode (usually controlled by the DTR pin and an AT command),
  amplifier shutdown when no sound plays.


## 3. Porting

### 3.1 How serious projects support several boards

- **One BSP per board:** `bsp/blackpill_f411/`, `bsp/esp32s3_devkit/`. Each
  implements the same headers (`board.h`, `uart.h`, `spi.h`, ...).
- **Build option for the board:** for example `cmake -DBOARD=blackpill_f411`.
  CMake then picks the right bsp folder, toolchain and linker script.
- **Board description in one header** (`board_config.h`): which display, which modem,
  which pins, which features exist (`HAS_SD_CARD`, `HAS_KEYPAD`).
- **services/ and ui/ do not change.** If porting forces changes there, a
  hardware detail leaked into an upper layer; fix the layering instead of adding
  `#ifdef BOARD_...` in the UI.

### 3.2 Moving to ESP32

- ESP-IDF uses FreeRTOS, so tasks, queues and notifications stay the same.
- Differences: two cores (pin tasks with `xTaskCreatePinnedToCore()`),
  spinlocks in critical sections, **stack sizes in bytes, not words**.
- The real gain is memory: an ESP32-S3 with PSRAM fits a colour 320x240 frame
  buffer (150 KB), which the F411 cannot.
- ESP-IDF has its own build system (CMake-based, `idf.py`). Usually the
  portable code becomes an ESP-IDF "component".

### 3.3 Colour display

- Controllers like ST7789 or ILI9341 over SPI with DMA.
- A full frame does not fit into the F411's RAM: draw in stripes (part of the
  screen at a time), or move to a retained-mode library like LVGL, which redraws
  only changed areas from small buffers.
- Because screens already separate state, event handling and drawing (stage 1,
  chapter 6), only the `draw` functions and the theme need to change.

### 3.4 Another modem

The AT engine, line parser, state machines and UI stay. Differences between
modems (init commands, URC names, audio commands, power-on timing) go into a
small "modem profile": a table of commands and timings per modem model.
