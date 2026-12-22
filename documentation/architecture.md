# Architecture

This document describes how the phone firmware is organized: which parts exist,
who is responsible for what, and how the parts talk to each other. It is written
to stay valid for all five stages of the project. The stage documents describe
what to build and in which order:

- [Stage 1 - user interface, UART control, debug logging](stage-1-ui-console-logging.md)
- [Stage 2 - LTE modem: network, calls and SMS](stage-2-lte-modem.md)
- [Stage 3 - speaker and microphone](stage-3-speaker-microphone.md)
- [Stage 4 - SD card, files and music](stage-4-sd-card.md)
- [Stage 5 - testing, fixes and porting](stage-5-testing-and-porting.md)

Most chapters end with a "How serious projects do it" part. It explains the
practices that professional embedded teams use for the same problem, and why.
You do not have to apply all of them at once. Treat them as a direction.


## 1. What we are building

A push-button mobile phone:

- a main display (SPI, monochrome 128x64 now, maybe colour later) with a simple
  interface: a horizontal strip of tiles that scrolls left and right, plus a
  status line at the top and/or bottom;
- a second, debug display (I2C, 128x64) that shows a live log of everything that
  happens inside the firmware;
- control from the PC over UART now, a real keypad later;
- an LTE module with a SIM card for calls and SMS (no mobile internet);
- a speaker and a microphone;
- an SD card for user files and music.

The firmware runs on FreeRTOS. Peripherals are programmed with the STM32 LL
(low-layer) library.


## 2. Hardware

### 2.1 The microcontroller

STM32F411CEU6 on a "Black Pill" board:

| Resource | Value | What it means for us |
|---|---|---|
| CPU | Cortex-M4F, up to 100 MHz (we run 96 MHz) | Enough for the UI, the modem, FatFs and even MP3 decoding |
| Flash | 512 KB | Code + fonts + icons + MP3 decoder fit with a lot of room |
| RAM | 128 KB | The main limit. A 1-bit 128x64 frame is 1 KB, but a colour 320x240 frame is 150 KB and does NOT fit |
| FPU | single precision | Float math is fast, but we still avoid floats where integers do the job |
| DMA | 2 controllers, 8 streams each | Lets peripherals move data while the CPU does other work |
| UART | USART1, USART2, USART6 | Console, modem, one spare |
| I2C | I2C1, I2C2, I2C3 | Debug display, later a keypad controller |
| SPI | five SPI blocks, several can work as I2S | Main display, SD card, audio |
| DAC | none | Sound must go out through I2S to an external chip (or PWM) |
| Crystals | 25 MHz HSE, 32.768 kHz LSE | HSE gives accurate clocks (needed for USB and good audio), LSE runs the RTC |
| On board | LED on PC13 (active low), button on PA0 | Heartbeat LED, spare button |

### 2.2 Parts we have and parts we will add

| Part | Interface | Stage |
|---|---|---|
| SSD1306/SH1106 128x64 OLED (main) | SPI1 | 1 |
| SSD1306 128x64 OLED (debug) | I2C1 | 1 (already works) |
| USB-UART adapter #1 (console) | USART1 | 1 (already works) |
| USB-UART adapter #2 | spare: modem simulator, sniffer | 2 |
| LTE module with SIM | USART2 + control pins | 2 |
| Speaker + microphone | through the modem and/or I2S | 3 |
| SD card module | SPI2 | 4 |
| Keypad (bought or self-made) | I2C1 (controller chip) or GPIO matrix | any time |

### 2.3 Pin reservation

Pins are a scarce resource on a 48-pin chip. Reserving them now avoids painful
re-wiring later. Check every alternate function (AF) against the datasheet or the
STM32CubeMX pinout view before wiring.

| Function | Peripheral | Pins | Stage |
|---|---|---|---|
| PC console | USART1 (AF7) | PA9 TX, PA10 RX | 1 |
| Debug OLED, later keypad controller | I2C1 (AF4) | PB6 SCL, PB7 SDA | 1 |
| Main OLED | SPI1 (AF5) | PA5 SCK, PA7 MOSI, PA4 CS, PB0 DC, PB1 RES | 1 |
| LTE modem | USART2 (AF7) | PA2 TX, PA3 RX, PB8 PWRKEY, PB9 RI | 2 |
| SD card | SPI2 (AF5) | PB13 SCK, PB14 MISO, PB15 MOSI, PB12 CS | 4 |
| Audio out (I2S amplifier or DAC) | I2S3 (AF6) | PB3 CK, PA15 WS, PB5 SD | 3 |
| Debugger | SWD | PA13, PA14 | - |
| USB (not used yet) | OTG FS | PA11, PA12 | - |
| LED, button | GPIO | PC13, PA0 | - |
| Free | - | PA1, PA6, PA8, PB4, PB10, (PB2 = BOOT1, PC14/PC15 = LSE crystal) | - |

PB3, PB4 and PA15 are JTAG pins after reset. With SWD only (PA13/PA14) they are
free to use.

### 2.4 Memory budget (rough, for the whole project)

| Item | RAM | Stage |
|---|---|---|
| FreeRTOS heap (task stacks, queues, TCBs) | 32 KB, later about 48 KB | 1 |
| Two u8g2 frame buffers (1 KB each) | 2 KB | 1 |
| Log queue (32 records x 64 bytes) | 2 KB | 1 |
| UART receive buffers | 0.25 KB console, 1 KB modem | 1, 2 |
| FatFs: file system object + a few open files | about 2 KB | 4 |
| Audio DMA double buffer | 4 - 8 KB | 3, 4 |
| MP3 decoder state + input buffer | about 25 - 35 KB | 4 |
| Main stack for interrupts (MSP) | 1 - 2 KB | 1 |
| **Total** | **about 75 - 100 KB of 128 KB** | |

It fits, but not by a huge margin. That is why the rules in chapter 7 matter.


## 3. The big picture: layers

The firmware is split into layers. Each layer only uses the layers below it.

```
+-------------------------------------------------------------------+
| ui/        screens, widgets, navigation           (UI task)       |
+-------------------------------------------------------------------+
| services/  log, console, input, modem, storage, audio, settings   |
|            (each service usually is one task with a queue)        |
+-------------------------------------------------------------------+
| drivers/   chips outside the MCU: SSD1306 (u8g2 port), modem      |
|            transport, SD card, keypad controller, audio amplifier |
+-------------------------------------------------------------------+
| bsp/       MCU peripherals: clock, gpio, uart, i2c, spi, dma,     |
|            i2s, timers. THE ONLY PLACE THAT INCLUDES LL HEADERS   |
+-------------------------------------------------------------------+
| deps/      FreeRTOS, STM32 LL + CMSIS, u8g2, printf,              |
|            later FatFs and an MP3 decoder                         |
+-------------------------------------------------------------------+
```

What each layer is responsible for:

- **bsp/ (board support package).** Knows registers, pins, clocks, interrupts
  and DMA channels. Offers simple functions like `uart1_write(buf, len)` or
  `spi1_write(buf, len)`. Knows nothing about displays, phones or menus.
- **drivers/.** Knows how to talk to one specific external chip: the SSD1306
  command set, the SD card protocol, the keypad controller registers. Uses bsp
  functions to move bytes. Knows nothing about tasks and menus.
- **services/.** The "brains" of each subsystem. The modem service knows AT
  commands and call states, the log service knows log levels, the storage
  service knows files. Usually each service is a FreeRTOS task with its own
  input queue.
- **ui/.** What the user sees and how keys are handled. It never touches
  hardware directly. It reads data from services and sends requests to them.

**The dependency rule:** calls go only downwards. When a lower layer needs to
tell something to an upper layer (a key was pressed, an SMS arrived), it does
not call the upper layer. It puts an event into a queue, or calls a callback
that the upper layer registered during init.

Why this is worth the effort:

1. Changing hardware touches only the lower layers. A colour display or an ESP32
   board means a new bsp and new drivers, while ui/ and services/ stay.
2. Upper layers can be compiled and tested on the PC, because they do not
   include any STM32 headers.
3. When a bug appears, the layer tells you where to look.

### 3.1 Example: what happens when you press "right"

```
PC terminal sends bytes ESC [ C
  -> USART1 receive interrupt (bsp/uart1.c) puts bytes into a stream buffer
  -> console task (services/console.c) wakes up, decodes ESC [ C as KEY_RIGHT
  -> input_post_key(KEY_RIGHT) puts an event into the UI queue
  -> UI task (ui/ui.c) wakes up, gives the event to the current screen
  -> home screen moves the carousel index by one and marks itself "dirty"
  -> UI task redraws: u8g2 draws into the frame buffer, SPI1 sends it to the OLED

In parallel, the console calls LOGI("in", "key RIGHT"):
  -> a log record goes into the log queue (the console does not wait)
  -> log task (lowest priority) picks it up when the CPU is free
  -> the line appears on the debug OLED and in the PC terminal
```

When the real keypad arrives, only the first two lines change. Everything from
`input_post_key()` downwards stays the same.


## 4. Tasks and how they talk

### 4.1 One owner per resource

Every peripheral and every external device has exactly one task that owns it.
Only the owner touches it. Other tasks ask the owner by sending a message.

- The UI task owns the main display.
- The log task owns the debug display.
- The modem task owns USART2 and the modem power pins.
- The storage task owns the SD card.
- The audio task owns I2S and its DMA.

Shared buses are the only exception. If the debug display and the keypad
controller both sit on I2C1, the bus driver (bsp/i2c1.c) protects each transfer
with a mutex. Each device on the bus still has one owner.

Why: if two tasks write to the same display or UART at the same time, the bytes
mix up, and that kind of bug appears once a day and is very hard to find. With
one owner it cannot happen by design.

### 4.2 Task list (all stages)

Priorities: higher number = more urgent. We plan for `configMAX_PRIORITIES = 7`
(0 is the idle task). Stack sizes are in words (1 word = 4 bytes on STM32).

| Task | Stage | Priority | Stack | Owns | Waits on |
|---|---|---|---|---|---|
| timer service (FreeRTOS) | 1 | 6 | 256 | software timers | internal queue |
| audio | 3 | 5 | 1024 | I2S3 + DMA | notification from DMA interrupt |
| modem | 2 | 4 | 768 | USART2, PWRKEY, RI | stream buffer + request queue |
| console | 1 | 3 | 384 | USART1 receive side | stream buffer |
| keypad | later | 3 | 256 | keypad controller | notification from EXTI interrupt |
| ui | 1 | 2 | 512 | SPI1 + main OLED | UI event queue |
| storage | 4 | 2 | 1024 | SPI2 + SD card | request queue |
| log | 1 | 1 | 384 | I2C1 debug OLED, log output to UART | log queue |
| blink | 1 | 1 | 128 | PC13 LED | vTaskDelayUntil |

Stack numbers are starting points. Measure the real usage (chapter 7) and adjust.

### 4.3 How to choose priorities

A simple rule used in real-time systems ("rate monotonic" thinking): **the
shorter the deadline, the higher the priority.**

- Audio has the hardest deadline. If the next buffer is not ready in a few
  milliseconds, you hear a click. Highest priority.
- The modem must read its lines before the receive buffer overflows. High.
- Key handling should feel instant (under about 50 ms). Medium.
- Drawing the UI can wait a few milliseconds. Medium-low.
- Logs are never urgent. Lowest.

A task with high priority must do short work and go back to waiting. If it spins
in a loop, all lower tasks starve.

### 4.4 Communication tools: which one to use

| Tool | Use it when | Example here |
|---|---|---|
| Queue | Pass fixed-size messages, there can be many senders | UI event queue, log queue, storage requests |
| Stream buffer | A stream of bytes, exactly ONE writer and ONE reader | UART interrupt -> console task |
| Message buffer | Variable-length messages, one writer, one reader | (optional) |
| Task notification | Wake up one specific task, optionally with a 32-bit value. The fastest and smallest tool | DMA finished -> audio task |
| Mutex | Protect a shared thing for a short time. Has priority inheritance | UART1 transmit, I2C1 bus |
| Event group | Wait until several conditions are true | "SIM ready" + "registered in network" |
| Software timer | Do something later or periodically without a separate task | modem status poll every 30 s |

Notes:

- Stream and message buffers assume one writer and one reader. With more
  writers you need a mutex around them, or use a queue instead.
- Never pass pointers to your local or stack data to another task. Copy the
  data into the message. A pointer to a `static const` string in flash is fine,
  because it never changes and never goes away.
- Inside an interrupt, use only the functions that end with `FromISR`.

### 4.5 Events for the UI

The UI task waits on one queue. Everything the UI must react to arrives as a
small event:

```c
typedef enum {
    UI_EV_KEY,       /* a button was pressed                       */
    UI_EV_TICK,      /* periodic tick: clock, blinking, animations  */
    UI_EV_MODEM,     /* stage 2: network, call or SMS news          */
    UI_EV_STORAGE,   /* stage 4: card inserted/removed, file done   */
} ui_event_type_t;

typedef struct {
    ui_event_type_t type;
    union {
        struct { key_code_t code; key_action_t action; } key;
        struct { uint16_t what; uint16_t arg; }          modem;
        struct { uint16_t what; uint16_t arg; }          storage;
    } u;
} ui_event_t;
```

Events are small (8 - 12 bytes). Large data (an SMS text, a contact list) is not
put into events. The event only says "something changed", and the UI asks the
service for a copy (see stage 1, "Getting data from other tasks").

### 4.6 Interrupt rules

- An interrupt handler (ISR) does the minimum: read the hardware, put data into a
  buffer, wake a task, return. All parsing and decisions happen in the task.
  This is called "deferred processing".
- Every interrupt that calls FreeRTOS functions must have an NVIC priority
  number of `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY` (5) or higher. On
  Cortex-M a lower number means more urgent, so 5..15 is allowed, 0..4 is not.
- Call `NVIC_SetPriorityGrouping(0)` once at startup (all priority bits are
  preemption bits), which is what FreeRTOS expects.

Planned interrupt priorities (lower number = more urgent):

| Interrupt | Priority | Why |
|---|---|---|
| I2S DMA (audio) | 5 | Must never be late |
| USART2 (modem) | 6 | Bytes arrive fast, must not be lost |
| USART1 (console) | 7 | Same, but less important |
| SPI and I2C DMA | 8 | Only signals "transfer done" |
| EXTI (keypad, modem RI) | 9 | Human speed |


## 5. Input: one format for all buttons

All input sources produce the same `key_code_t` values: LEFT, RIGHT, UP, DOWN,
OK, BACK, CALL, END, 0-9, STAR, HASH. Each key event also has an action: PRESS,
LONG (held for a while) or REPEAT (still held).

- Stage 1: the console task turns terminal keys into these codes.
- Later: the keypad driver produces exactly the same codes.

The UI never knows where a key came from. Both sources can even work at the
same time, which is useful for automated tests: a PC script can "press" keys
over UART while you also use the real keypad.


## 6. Logging pipeline

```
any task: LOGI("modem", "registered, rssi=%d", rssi)
   |  formats text into a 64-byte record, xQueueSend with timeout 0
   |  (queue full -> record dropped, dropped counter + 1; the caller never waits)
   v
log queue (32 records)
   |
   v
log task (lowest priority)
   +--> debug OLED: scrolling text, redrawn at most every 50 ms
   +--> UART1: "[    12.345] I modem: registered, rssi=17"
```

Important properties:

- **Logging never blocks the caller.** A slow display must not slow down the
  modem or the UI.
- **Losses are visible.** If records were dropped, the log task prints
  "!dropped N", so you know the picture is incomplete.
- **Panic path.** When the system crashes (HardFault, failed assert, stack
  overflow), queues and tasks cannot be trusted any more. A separate function
  writes directly into the UART registers by polling.

Details are in stage 1.


## 7. Memory rules

1. **Create everything at startup.** All tasks, queues, mutexes and buffers are
   created during initialization and live forever. No `malloc`/`free` and no
   task creation or deletion while the phone is running. This rules out memory
   fragmentation and "out of memory after 3 days" bugs.
2. **Prefer static memory.** Big buffers (frame buffers, audio buffers) are
   `static` arrays, so the linker tells you at build time if RAM is exhausted.
   FreeRTOS objects can be created dynamically at startup (heap_4) or statically
   (`xTaskCreateStatic`, `xQueueCreateStatic`). Both are fine if done only once.
3. **Constant data goes to flash.** Tables, strings, fonts and icons are marked
   `static const`. Then they stay in flash and do not use RAM.
4. **Measure, do not guess.**
   - `uxTaskGetStackHighWaterMark()` shows the minimum stack space a task has
     ever had left. Size each stack as (used + 25..50 % margin).
   - `xPortGetMinimumEverFreeHeapSize()` shows how close the heap came to empty.
   - `make elfsize` and the map file (`build/push-buttons-phone.map`) show what takes
     flash and RAM. `arm-none-eabi-nm --size-sort -S build/push-buttons-phone` lists the
     biggest symbols.
5. **Detect overflows.** Keep `configCHECK_FOR_STACK_OVERFLOW 2` and
   `configUSE_MALLOC_FAILED_HOOK 1` enabled during development.


## 8. Errors and faults

### 8.1 Return codes

One project-wide status type, instead of a different `uint8_t` meaning in every
file:

```c
/* sources/core/include/core/errors.h */
typedef enum {
    ERROR_OK = 0,
    ERROR_TIMEOUT,       /* hardware did not answer in time         */
    ERROR_INIT_GPIO,     /* which part of board_init() failed       */
    ERROR_INIT_UART,
    ERROR_INIT_I2C,
} ErrorCode;
```

Codes to add when the first function needs them: `ERROR_NACK` (I2C device did not
acknowledge), `ERROR_BUSY` (resource is in use, try later), `ERROR_BAD_PARAM`,
`ERROR_NO_MEMORY` (buffer or queue is full), `ERROR_NOT_READY` (no SIM, no SD
card).

Every function that can fail returns `ErrorCode`, and every caller checks it. Two
macros from `core/core.h` make this short: `CHECK(f())` passes the error of `f` up,
`CHECKR(f(), ERROR_X)` replaces a foreign error code (LL, u8g2) with ours.

### 8.2 Errors vs bugs

- An **error** is a situation that can happen in normal life: no SIM card, no
  network, the SD card was removed, the display does not answer. The code must
  handle it: retry, show a message, continue without the feature.
- A **bug** is something that must never happen if the code is correct: a NULL
  pointer where it is forbidden, an index out of range, an impossible state.
  For bugs we use `configASSERT()`. It stops the system loudly (log + breakpoint)
  so the bug is found during development, not hidden.

### 8.3 Never wait forever

Every loop that waits for hardware (a flag, a response) has a timeout. Without a
timeout, one disconnected wire freezes the whole task forever. With a timeout,
you get `ERROR_TIMEOUT`, a log line, and a chance to recover.

### 8.4 Recovery ladder

When something keeps failing, escalate step by step:

1. Retry the operation (for example 3 times).
2. Reset the peripheral (re-init I2C, recover the bus).
3. Reset the external device (power-cycle the modem with PWRKEY).
4. Reset the whole MCU (the watchdog does it if a task hangs).

### 8.5 Fault handlers

- `vApplicationStackOverflowHook()`: prints the task name through the panic path.
- `vApplicationMallocFailedHook()`: prints "malloc failed".
- `HardFault_Handler()`: prints the stacked PC and LR (the place where the crash
  happened) and the fault status registers CFSR, HFSR, BFAR, MMFAR. With the PC
  value and `arm-none-eabi-addr2line -e build/push-buttons-phone 0x...` you get the
  exact source line.
- **Reset reason.** At boot, read `RCC->CSR` and log why the MCU restarted:
  power-on, pin reset, software reset, watchdog, brown-out. Then clear the flags.
  This one line in the log saves hours.

### 8.6 Watchdog (stage 5)

The independent watchdog (IWDG) resets the MCU if nobody "kicks" it in time. Do
not kick it from a timer or the idle task, because that only proves that the
timer or the idle task works. The usual pattern: every important task reports
"I am alive" to a supervisor; the supervisor kicks the IWDG only when all tasks
have reported recently. Then a hang in any single task causes a reset.


## 9. Directory layout and naming

```
push-buttons-phone/
  Makefile, ReadMe.md
  cmake/            toolchain file, common warning flags (cp-warnings)
  documentation/    these documents
  sources/          the firmware; every directory is a separate module
    CMakeLists.txt  only the list of modules
    app/            main.c: init order and task creation; FreeRTOS hooks
    core/           error codes and common macros, no hardware
    bsp/
      include/bsp/  the contract: headers, the same for every board
      blackpill_f411/
        include/blackpill_f411/  headers of the board: board_config, clock, gpio
        src/        board, clock, gpio, i2c, uart, system_stm32f4xx
        startup/    startup assembly (vector table)
        linker/     linker script
        config/     FreeRTOSConfig.h (FreeRTOS includes it without a directory)
    drivers/        SSD1306, later u8g2 port, modem_io, sdcard, keypad
    services/       log, console, input, later modem, storage, audio, settings
    ui/             ui core, layout, strings, widgets, screens
    deps/           third-party code, never edited by hand
                    (FreeRTOS, STM32CubeF4, u8g2, printf; later FatFs, MP3)
  tests/            unit tests for the PC, a separate CMake project
  tools/            PC scripts: modem simulator, screenshot converter, test runner
```

### 9.1 Modules and who links whom

A module is `CMakeLists.txt` + `src/` + `include/<module directory>/`. There are no
headers in `src/`. Headers are always included with the module name: `#include "bsp/uart.h"`, `#include "core/errors.h"`.
This also avoids name clashes, for example `bsp/timers.h` and `timers.h` from
FreeRTOS.

| Target | Directory | Links to |
|---|---|---|
| `push-buttons-phone` | `app/` | `cp-board` and every module it uses |
| `cp-ui` | `ui/` | `cp-services`, `u8g2` |
| `cp-services` | `services/` | `cp-drivers`, `cp-bsp`, `free_rtos` |
| `cp-drivers` | `drivers/` | `cp-bsp` |
| `cp-board` | `bsp/<board>/` | `cp-bsp`, `stm32_ll` |
| `cp-bsp` | `bsp/` | `cp-core` |
| `cp-core` | `core/` | nothing |

`cp-bsp` is only headers, `cp-board` is the code behind them. **Only `app` links
`cp-board`.** All other modules know the contract but not the board, so the board
can be replaced by another one, or by a fake one in tests.

The startup file, the linker script and `FreeRTOSConfig.h` belong to the board,
because they depend on the chip: memory sizes, interrupt vectors, CPU clock.

### 9.2 How to add a board

1. Copy `sources/bsp/blackpill_f411` to `sources/bsp/<board>` and rename the
   directory inside `include/` too.
2. Change the startup file, the linker script, `clock.c`, the pin table in
   `gpio.c`, `board_config.h` (CPU clock), `FreeRTOSConfig.h` and the chip name
   (`STM32F411xE`) in its `CMakeLists.txt`. Keep the target names `cp-board` and
   `freertos_config`.
3. `make clean && make BOARD=<board>`.

The rest of the firmware needs only the functions from `bsp/*.h`. `board_init()`
from `bsp/board.h` starts everything in the right order: pins first, so that the
LED can show an error, then the clock, then UART and I2C. `clock.h` and `gpio.h`
in `include/<board>/` are private to the board: code outside of the board includes
only `bsp/*.h`.

If the CPU is not a Cortex-M4F, it also needs its own toolchain file (`-mcpu` and
FPU flags; pass it with `make TOOLCHAIN=...`) and another FreeRTOS port in
`deps/FreeRTOS/portable`.

### 9.3 How to add a test

`make test` builds `tests/` with the normal PC compiler and runs everything.

1. Add the module with `add_subdirectory()` in `tests/CMakeLists.txt`.
2. Write `tests/test_<module>.c` with its own `main()` that returns 0 on success.
3. Add `add_executable()`, `target_link_libraries()` and `add_test()`.

If the module calls bsp functions, write a fake: a `.c` file in `tests/` that
includes the same `bsp/*.h` and, for example, stores the sent bytes in an array.

### 9.4 Naming conventions

- One module = one `.c` + one `.h` with the same name.
- Every public function starts with the module name: `uart1_write()`,
  `log_write()`, `ui_push()`, `modem_request_dial()`.
- Types in the code are CamelCase: `ErrorCode`, `PinConfig`. Examples in these
  documents still use the `_t` style (`ui_event_t`).
- Macros and constants are UPPER_CASE.
- Functions and variables used only inside one file are `static`.
- Pins live in one place: the table in `gpio.c` of the board, one line per pin,
  not scattered as `GPIOB, LL_GPIO_PIN_0` across the code.


## 10. Portability (ESP32, other displays)

Thanks to the layers, a move to another board means:

- **New board in bsp/** (see 9.2): ESP-IDF drivers instead of LL.
- **New u8g2 callbacks**: the same idea, other functions inside.
- **services/ and ui/** stay almost the same, because ESP-IDF also uses FreeRTOS.

Things to know about ESP32 in advance:

- ESP-IDF FreeRTOS runs on two cores (SMP). Tasks can be pinned to a core with
  `xTaskCreatePinnedToCore()`. Critical sections take a spinlock argument.
- In ESP-IDF, **task stack sizes are given in bytes, not words.** Multiply our
  numbers by 4.
- The ESP32-S3 with PSRAM has enough memory for a colour 320x240 frame buffer.
  That, not CPU speed, is the real reason to move: the F411 is fast enough for
  everything in this project except big colour frame buffers.


## 11. How serious projects do it

### 11.1 Layers and a hardware abstraction layer (HAL)

Almost every professional firmware has a layer that hides the hardware. Vendors
ship their own (STM32 HAL, ESP-IDF drivers), RTOS projects like Zephyr have a
device model, and many companies write a thin layer of their own on top. The
goal is always the same: application code says "send these bytes to the
display", not "write 0x40 to register DR of SPI1". Teams typically keep a rule
like "no vendor header may be included outside bsp/", and code review checks
it. You can even enforce it in CMake: give the LL include path only to the bsp
library target, so any other file that tries `#include "stm32f4xx_ll_gpio.h"`
fails to compile.

### 11.2 Active objects (message passing instead of shared variables)

An "active object" is a task that owns its data and talks to the world only
through its event queue: it waits for a message, handles it to the end, and
waits again. Nobody else touches its data. Frameworks like QP (Quantum Leaps)
are built on this idea, and so are many automotive and medical systems. The big
advantage: you almost never need mutexes, because data is never shared. Our
services (modem, storage, log, UI) follow this pattern.

### 11.3 Static allocation and "no malloc after init"

Safety standards (MISRA C for cars, many medical and aerospace rules) forbid or
strongly limit dynamic memory after startup. The reason: `malloc` can fail at
an unpredictable moment, and memory can fragment after days of work. The usual
compromise: allocate everything once at boot, then never free. FreeRTOS supports
this fully with the `...Static` functions.

### 11.4 Short interrupts, work in tasks

Professional code keeps ISRs tiny: clear the flag, move the byte, notify the
task. Long ISRs block other interrupts, make timing unpredictable and cannot
use blocking RTOS calls. Linux calls this "top half / bottom half", Zephyr calls
it "work queues"; in FreeRTOS it is "notify a task from the ISR".

### 11.5 Configuration in one place

Pins, clock speeds, buffer sizes, task priorities and stack sizes live in a few
configuration files (`board_config.h`, `FreeRTOSConfig.h`, the pin table), not as
magic numbers inside the code. When a second board appears, there is one place
to change. Compiler flags work the same way: set common flags once (for example
in an INTERFACE CMake target that all libraries link to), not copied into every
`CMakeLists.txt`.

### 11.6 Coding standard and strict warnings

Companies use a coding standard (MISRA C, CERT C, Barr Group Embedded C, or an
internal one) and treat compiler warnings as errors. This project already has
`-Wall -Wextra -Werror -Wconversion` and more, which is a very good start. Add
static analysis later (cppcheck, clang-tidy, `gcc -fanalyzer`): it finds NULL
dereferences, buffer overruns and uninitialized variables without running the
code.

### 11.7 Defensive programming

- Check every parameter that comes from outside the module.
- Every wait has a timeout.
- Every `switch` has a `default` branch, even if it only asserts.
- Every buffer write checks the size (`snprintf`, never `sprintf`).
- Asserts for "impossible" situations stay enabled during development.

### 11.8 Architecture Decision Records (ADR)

When you make an important decision (u8g2 instead of LVGL, which modem, why SPI
for the SD card), write 5-10 lines in `documentation/decisions/NNNN-title.md`:
the context, the options, the decision, the consequences. In half a year you
will not remember why you chose something. The ADR remembers it for you, and it
stops you from re-arguing settled questions.


## 12. Known issues in the current code

Found while reviewing the code before stage 1. Fixing them is part of stage 1.

### 12.1 Open

1. **No timeouts.** All `while (!flag) {}` loops in `i2c.c` and `uart.c` wait
   forever, and I2C does not check for NACK (the AF flag). An unplugged display
   freezes the task.
2. **CPU and section flags live in `stm32_cmsis`.** The flags
   `-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
   -ffunction-sections -fdata-sections` are INTERFACE options of `stm32_cmsis`,
   so only targets that link `stm32_cmsis` get them. Libraries that do not need
   CMSIS (u8g2, printf, later FatFs and the MP3 decoder) will be built without
   them: wrong float ABI (link error) and unused fonts kept in flash. Better:
   set the flags once in `cmake/arm-none-eabi.cmake` (`CMAKE_C_FLAGS_INIT`,
   `CMAKE_ASM_FLAGS_INIT`, and the CPU flags in `CMAKE_EXE_LINKER_FLAGS_INIT`),
   then every target gets them automatically. After that, remove the duplicated
   `-mcpu ... -mfloat-abi=hard` lines from the LL, FreeRTOS and top-level
   `CMakeLists.txt`.

### 12.2 Fixed

- **Heap was 4 KB, stack overflow checking was off**: now 32 KB, overflow and
  malloc hooks are on (reasons for all values: stage 1, chapter 9).
- **Tickless idle disturbed debugging**: off until we work on power saving.
- **I2C ran at 5 kHz** (default of `LL_I2C_StructInit()`): now 400 kHz in
  `i2c_init()`, a 1 KB frame takes about 23 ms instead of 1.8 s.
- **PLLI2S was enabled with the comment "I2C"**: removed from `setup_clock()`.
  It comes back in stage 3 for I2S audio.
- **`stream_buffer.c` was not built**: added to
  `sources/deps/FreeRTOS/CMakeLists.txt`.
- **Libraries were built without `-ffunction-sections -fdata-sections`**: the
  flags now reach LL, FreeRTOS and the executable through `stm32_cmsis` (see
  open item 2 for the remaining part).


## 13. Glossary

| Term | Meaning |
|---|---|
| BSP | Board Support Package: code that knows this specific board and MCU |
| HAL | Hardware Abstraction Layer: functions that hide hardware details |
| LL | STM32 "low layer" library: thin inline functions over registers |
| ISR | Interrupt Service Routine: the function the CPU runs on an interrupt |
| DMA | Direct Memory Access: hardware that copies data without the CPU |
| IPC | Inter-Process Communication: queues, notifications, mutexes |
| HWM | High-Water Mark: the most stack a task has ever used |
| URC | Unsolicited Result Code: a message the modem sends on its own (RING, +CMTI) |
| UCS2 | 16-bit text encoding used for SMS in non-Latin languages |
| CSFB | Circuit Switched FallBack: an LTE phone falls back to 2G/3G for a call |
| VoLTE | Voice over LTE: calls directly in the LTE network |
| FatFs | Popular small FAT file system library by ChaN |
| HIL | Hardware-In-the-Loop: automated tests running on the real device |
