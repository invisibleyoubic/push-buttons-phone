# Stage 1: user interface, UART control and debug logging

Read [architecture.md](architecture.md) first. It explains the layers, tasks and
rules that this stage follows.

Stage 1 tasks (from the original plan):

- implement a UI library or integrate an existing one;
- draw and show the interface itself;
- implement control over UART;
- implement logging to the second display.

Decisions already made for this stage:

- main display: SSD1306 (or SH1106) 128x64, SPI;
- debug display: SSD1306 128x64, I2C (already works);
- graphics library: **u8g2**;
- text: Latin only for now (but the code is prepared for UTF-8 and Cyrillic).


## 1. Goal and "definition of done"

Stage 1 is finished when all of this is true:

- [ ] After power-on, the debug OLED shows boot log lines (clock, buses, tasks),
      and the same lines appear in the PC terminal with timestamps.
- [ ] The main OLED shows a status bar and a strip of tiles.
- [ ] Arrow keys in the terminal scroll the tiles, Enter opens a tile, Backspace
      goes back. Every key press is visible as a log line.
- [ ] The "System" tile shows free heap, uptime and per-task stack usage.
- [ ] Typing `:` in the terminal enters command mode (`:help`, `:heap`,
      `:tasks`, ...).
- [ ] A flood of log messages (`:logspam 500`) does not slow down the UI.
- [ ] Unplugging the debug display does not freeze anything: errors are
      reported over UART, the phone keeps working.
- [ ] The build passes with all current `-Werror` flags.


## 2. Wiring

### 2.1 Main display (SSD1306/SH1106, SPI)

Typical 7-pin module. Labels differ between sellers; the meaning is the same.

| OLED pin | Meaning | Black Pill pin |
|---|---|---|
| GND | ground | G |
| VCC | power | 3V3 |
| D0 (also SCK, CLK) | SPI clock | PA5 |
| D1 (also MOSI, SDA, DIN) | SPI data | PA7 |
| RES (RST) | reset, active low | PB1 |
| DC (also A0) | data/command select | PB0 |
| CS | chip select, active low | PA4 |

Some modules can work in I2C or SPI mode, selected by solder bridges or
resistors on the back. Make sure yours is in 4-wire SPI mode.

### 2.2 Debug display (SSD1306, I2C)

| OLED pin | Black Pill pin |
|---|---|
| GND | G |
| VCC | 3V3 |
| SCL | PB6 |
| SDA | PB7 |

I2C needs pull-up resistors on SCL and SDA. Most OLED modules already have
them. If yours does not (the bus does not work at all), add 4.7 kOhm from each
line to 3.3 V.

### 2.3 Console (USB-UART adapter)

| Adapter | Black Pill |
|---|---|
| TX | PA10 (USART1 RX) |
| RX | PA9 (USART1 TX) |
| GND | G |

TX always goes to RX. Use 3.3 V logic on the adapter. Do not connect the
adapter's power pin if the board is already powered from USB or the ST-Link:
two power sources fighting each other can damage something.

### 2.4 Decoupling

Put a 100 nF ceramic capacitor between VCC and GND close to each display module
(many modules already have one). Your 10 pF capacitors are too small for this
job. They filter radio-frequency noise (useful in stage 2), but they cannot
smooth power.


## 3. What we build: overview

```
             +-------------------+
 PC keys --> | USART1 RX IRQ     |--stream buffer--+
             +-------------------+                 |
                                                   v
                                         +-------------------+
                                         | console task  (3) |--LOG-->+
                                         +-------------------+        |
                                                   | key events       |
                                                   v                  |
                                         +-------------------+        |
                                         | ui task       (2) |--LOG-->+
                                         | owns main OLED    |        |
                                         +-------------------+        |
                                                   | u8g2 + SPI1      |
                                                   v                  v
                                              main OLED        +-------------+
                                                               | log queue   |
                                                               +-------------+
                                                                      |
                                                                      v
                                                         +----------------------+
                                                         | log task         (1) |
                                                         | owns debug OLED      |
                                                         +----------------------+
                                                            |               |
                                                     u8g2 + I2C1      UART1 TX (mutex)
                                                            v               v
                                                       debug OLED      PC terminal

 blink task (1): toggles the LED every second ("the system is alive")
```

The numbers in brackets are task priorities.


## 4. Low-level drivers (bsp)

The old `setup.c` is already split into `clock.c` and `gpio.c`. `i2c.c` and
`uart.c` are moved to `sources/bsp/blackpill_f411/src/` unchanged and still need
the improvements below.

### 4.1 A time base for timeouts

Timeouts need a clock. `xTaskGetTickCount()` does not move before the scheduler
starts, and our drivers are also used during init. So the bsp gets its own time
function based on the Cortex-M4 cycle counter (DWT), which runs always:

```c
/* bsp/time.c */
void bsp_time_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;  /* enable the trace block */
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;             /* start counting cycles  */
}

uint32_t bsp_cycles(void) { return DWT->CYCCNT; }

/* true if more than 'us' microseconds passed since 'start' */
bool bsp_elapsed_us(uint32_t start, uint32_t us)
{
    return (DWT->CYCCNT - start) >= us * (SystemCoreClock / 1000000u);
}
```

The subtraction `CYCCNT - start` works correctly even when the counter wraps
around (unsigned arithmetic), as long as the timeout is shorter than about 44 s
at 96 MHz.

### 4.2 I2C1

Changes compared to the current `i2c.c`:

1. **Speed:** `init.ClockSpeed = 400000;` (400 kHz). The default from
   `LL_I2C_StructInit()` is 5000 (5 kHz), which is why a frame takes almost two
   seconds now.
2. **One generic function** instead of `i2c_turn_on()` and `i2c_send()`:

   ```c
   ErrorCode i2c1_write(uint8_t addr7, const uint8_t *data, size_t len);
   ```

   The SSD1306 init sequence moves out of the driver: u8g2 sends it.
3. **Timeouts and NACK detection.** Pseudo-code:

   ```
   lock the bus mutex (if the scheduler is running)
   generate START;            wait for SB   (timeout -> ERROR_TIMEOUT)
   send address (addr7 << 1); wait for ADDR or AF
       if AF (NACK): clear AF, generate STOP, return ERROR_NACK
   clear ADDR (read SR1, then SR2)
   for each byte: wait for TXE (or AF); write the byte to DR
   wait for BTF; generate STOP
   unlock the mutex; return ERROR_OK
   ```

   On any error: generate STOP, and if the BUSY flag stays set, re-initialize
   the peripheral.
4. **Bus recovery at init.** If the MCU was reset in the middle of a transfer,
   a slave can keep SDA low forever. The standard fix: before enabling I2C,
   configure SCL as a GPIO output and toggle it 9 times, then generate a STOP
   condition by hand. Then switch the pins back to the I2C alternate function.

### 4.3 SPI1

```c
ErrorCode spi1_init(void);                              /* master, mode 0, 8 bit */
ErrorCode spi1_write(const uint8_t *data, size_t len);  /* blocking for now      */
```

- SPI1 is on APB2 (96 MHz). The SSD1306 allows up to 10 MHz. Prescaler 16
  gives 6 MHz: a full frame (1 KB) takes about 1.4 ms, which is plenty fast. You
  can try prescaler 8 (12 MHz), which often works but is outside the datasheet.
- **Important detail:** after writing the last byte, wait until `BSY` is
  cleared, not only `TXE`. `TXE` means "the transmit buffer is empty", but the
  last byte is still being shifted out. If CS goes high too early, the display
  loses the last byte.

### 4.4 USART1

Receive side: interrupt + stream buffer.

```c
static StreamBufferHandle_t rx_stream;
static volatile uint32_t rx_overflows;

void USART1_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;

    if (LL_USART_IsActiveFlag_RXNE(USART1) || LL_USART_IsActiveFlag_ORE(USART1)) {
        uint8_t byte = LL_USART_ReceiveData8(USART1);  /* reading SR then DR also clears ORE */
        if (xStreamBufferSendFromISR(rx_stream, &byte, 1, &woken) != 1) {
            rx_overflows++;      /* console task too slow: count, do not block */
        }
    }
    portYIELD_FROM_ISR(woken);   /* switch to the console task right away if it woke up */
}
```

At init: `LL_USART_EnableIT_RXNE(USART1)`, `NVIC_SetPriority(USART1_IRQn, 7)`,
`NVIC_EnableIRQ(USART1_IRQn)`.

Transmit side: `uart1_write(buf, len)` stays polling, but is protected by a
mutex, because both the log task and the console send text. Plus a separate
`uart1_panic_write(const char *s)` without a mutex and without FreeRTOS calls,
for crash messages.

### 4.5 How serious projects do drivers

- **The same API shape everywhere:** `xxx_init()`, `xxx_deinit()`, operations
  that return `ErrorCode`, no hidden global state visible outside the module.
  When every driver looks the same, the code is easy to read and to replace.
- **Three levels of a driver: polling -> interrupt -> DMA.**
  - Polling: the CPU waits for each byte. Simple and good for a start, but the
    CPU does nothing else meanwhile.
  - Interrupt: the CPU gets an interrupt per byte. Good for receiving
    unpredictable input (UART RX).
  - DMA: the hardware moves the whole buffer and interrupts once at the end. The
    task sleeps on a notification meanwhile. Needed for big transfers (colour
    display, SD card, audio).

  Professional drivers start with polling to make it work, then move to DMA
  where it matters, keeping the same API so the callers do not change.
- **Bus recovery and re-init** are standard parts of I2C drivers in production,
  because real devices see glitches, ESD and resets in the middle of transfers.
- **Error counters.** Drivers count errors (NACKs, timeouts, overruns) in
  variables you can print with a console command. A rising counter shows a
  hardware problem long before it becomes a visible failure.


## 5. Graphics: u8g2

### 5.1 Why u8g2

- Made exactly for small monochrome displays; supports SSD1306, SH1106 and
  dozens of others.
- Hundreds of fonts, including Cyrillic ones, and icon fonts.
- Drawing functions: pixels, lines, boxes, frames, rounded frames, circles,
  bitmaps, text, UTF-8 text.
- Plain C, no dynamic memory, easy to connect to any MCU through callbacks.
- Has a built-in text terminal (`u8log`), ideal for the debug display.

### 5.2 Adding u8g2 to the build

Copy the `csrc/` folder from the u8g2 repository
(https://github.com/olikraus/u8g2) to `sources/deps/u8g2/csrc/` and add a
`sources/deps/u8g2/CMakeLists.txt`:

```cmake
file(GLOB U8G2_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/csrc/*.c)

add_library(u8g2 STATIC ${U8G2_SOURCES})

# SYSTEM: warnings from u8g2 headers do not break our strict -Werror build
target_include_directories(u8g2 SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/csrc)

target_compile_options(u8g2 PRIVATE
    -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
    -ffunction-sections -fdata-sections   # REQUIRED: lets the linker drop unused fonts
    -Os                                   # small and fast even in Debug builds
)
```

`-fdata-sections` is not optional here: the fonts file contains hundreds of
fonts. With the flag, every font is its own section and the linker keeps only
the ones you use. Without it, all of them are linked and the flash overflows.

### 5.3 How u8g2 talks to the hardware

u8g2 does not know your MCU. You give it two callback functions:

1. **byte callback**: "send these bytes", "set DC", "start/end a transfer";
2. **gpio-and-delay callback**: "set the CS/DC/RESET pin", "wait N
   milliseconds".

SPI byte callback for the main display:

```c
static uint8_t byte_spi_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
    switch (msg) {
    case U8X8_MSG_BYTE_INIT:
        u8x8_gpio_SetCS(u8x8, u8x8->display_info->chip_disable_level);
        break;
    case U8X8_MSG_BYTE_SET_DC:
        u8x8_gpio_SetDC(u8x8, arg_int);
        break;
    case U8X8_MSG_BYTE_START_TRANSFER:
        u8x8_gpio_SetCS(u8x8, u8x8->display_info->chip_enable_level);
        break;
    case U8X8_MSG_BYTE_SEND:
        (void)spi1_write((const uint8_t *)arg_ptr, arg_int);
        break;
    case U8X8_MSG_BYTE_END_TRANSFER:
        u8x8_gpio_SetCS(u8x8, u8x8->display_info->chip_disable_level);
        break;
    default:
        return 0;
    }
    return 1;
}
```

I2C byte callback for the debug display. u8g2 sends data in small pieces
between START and END; we collect them and send one I2C transfer at the end:

```c
static uint8_t byte_i2c_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
    static uint8_t buf[64];    /* only the log task uses this display */
    static size_t  len;

    switch (msg) {
    case U8X8_MSG_BYTE_INIT:
        break;                 /* i2c1_init() was already called */
    case U8X8_MSG_BYTE_START_TRANSFER:
        len = 0;
        break;
    case U8X8_MSG_BYTE_SEND:
        configASSERT(len + arg_int <= sizeof(buf));
        memcpy(&buf[len], arg_ptr, arg_int);
        len += arg_int;
        break;
    case U8X8_MSG_BYTE_END_TRANSFER:
        last_i2c_status = i2c1_write(u8x8_GetI2CAddress(u8x8) >> 1, buf, len);
        break;
    default:
        return 0;
    }
    return 1;
}
```

u8g2 cannot receive an error from the callback, so we store it in
`last_i2c_status` and check it after each `u8g2_SendBuffer()`.

GPIO and delay callback for the main display:

```c
static uint8_t gpio_delay_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
    (void)u8x8;
    (void)arg_ptr;

    switch (msg) {
    case U8X8_MSG_GPIO_AND_DELAY_INIT:
        break;                                 /* pins are set up in bsp/gpio.c */
    case U8X8_MSG_DELAY_MILLI:
        delay_ms(arg_int);                     /* vTaskDelay, rounded UP to whole ticks */
        break;
    case U8X8_MSG_DELAY_10MICRO:
        delay_us(10u * arg_int);               /* busy wait on the DWT counter */
        break;
    case U8X8_MSG_DELAY_100NANO:
    case U8X8_MSG_DELAY_NANO:
        __NOP(); __NOP(); __NOP(); __NOP();    /* a few cycles are enough at 96 MHz */
        break;
    case U8X8_MSG_GPIO_CS:    pin_write(PIN_OLED_CS,  arg_int); break;
    case U8X8_MSG_GPIO_DC:    pin_write(PIN_OLED_DC,  arg_int); break;
    case U8X8_MSG_GPIO_RESET: pin_write(PIN_OLED_RES, arg_int); break;
    default:
        return 0;
    }
    return 1;
}
```

The I2C display has no CS/DC/RESET pins, so it gets a smaller callback that
only handles the delays.

Why "rounded up" in `delay_ms`: if the tick is 10 ms and u8g2 asks for 1 ms,
`pdMS_TO_TICKS(1)` is 0, and `vTaskDelay(0)` does not wait at all. The reset
pulse would then be too short. Rounding up always waits at least the requested
time.

### 5.4 Setting up the two displays

```c
/* main display, owned by the UI task */
u8g2_Setup_ssd1306_128x64_noname_f(&g_main, U8G2_R0, byte_spi_cb, gpio_delay_cb);
/* for SH1106:  u8g2_Setup_sh1106_128x64_noname_f(...)  - choose with a #define in board_config.h */
u8g2_InitDisplay(&g_main);       /* sends the controller init sequence, display stays off */
u8g2_SetPowerSave(&g_main, 0);   /* display on */

/* debug display, owned by the log task */
u8g2_Setup_ssd1306_i2c_128x64_noname_f(&g_dbg, U8G2_R0, byte_i2c_cb, gpio_delay_i2c_cb);
u8x8_SetI2CAddress(&g_dbg.u8x8, 0x78);   /* 0x3C shifted left, u8g2 wants it this way */
u8g2_InitDisplay(&g_dbg);
u8g2_SetPowerSave(&g_dbg, 0);
```

Rules:

- Each display is initialized **inside the task that owns it**, after the
  scheduler has started (the delays use `vTaskDelay`).
- The `_f` ending means "full buffer": u8g2 keeps the whole 1 KB frame in RAM.
  You draw everything, then send it all with `u8g2_SendBuffer()`. With 128 KB of
  RAM, 2 KB for two frames is nothing, and it is the simplest mode.
  (`_1` and `_2` are "page modes" that save RAM but redraw the picture 8 or 4
  times per frame. Not needed here.)
- Drawing pattern: `u8g2_ClearBuffer()` -> draw functions -> `u8g2_SendBuffer()`.

### 5.5 Fonts and icons

Choose a few fonts and use only them (each costs flash):

| Use | Font | Size |
|---|---|---|
| Debug log | `u8g2_font_4x6_tf` | 32 columns x 10 lines on 128x64 |
| Status bar, small text | `u8g2_font_5x7_tf` | 25 characters per line |
| Normal UI text, labels | `u8g2_font_6x10_tf` | 21 characters per line |
| Big digits (dialer, clock) | `u8g2_font_10x20_tf` or similar | |
| Tile icons, 32x32 | `u8g2_font_open_iconic_*_4x_t` | one glyph = one icon |
| Small icons, 16x16 | `u8g2_font_open_iconic_*_2x_t` | |

The font list with pictures is in the u8g2 wiki ("fntlistall"). The `_tf`
suffix means "transparent, full character set"; `_tr` means "only the first
128 characters" (smaller). For Cyrillic later, take fonts with `_t_cyrillic` in
the name.

Icon fonts: every icon is a character. You find the code of the icon you need
in the font table (for example a phone, an envelope, a note, a folder, a gear)
and draw it with `u8g2_DrawGlyph()`. Put the codes into one header
(`ui/icons.h`) with names like `ICON_PHONE`, so nobody has to remember numbers.

You can also draw your own icons as bitmaps (XBM format) with any pixel editor
and draw them with `u8g2_DrawXBM()`.


## 6. The user interface in depth

This is the most important chapter of stage 1. The display driver is the easy
part. The hard part is to organize the interface so that it stays simple when
you have 20 screens, incoming calls interrupting the user, and data arriving
from the modem and the SD card.

### 6.1 The main idea: separate data, picture and reactions

Every UI framework, from phones to car dashboards, separates three things:

1. **Model (data):** what is true. Signal level, operator name, list of SMS,
   current call state. It belongs to the services (modem, storage), not to the
   UI.
2. **View (picture):** how the data looks on the screen. A function that takes
   the data and draws pixels. It changes nothing.
3. **Controller (reactions):** what happens when a key is pressed or an event
   arrives. It changes state and asks services to do things.

This is called MVC (Model-View-Controller). Variants are MVP and MVVM, but the
idea is the same: **drawing code never changes data, and key handling never
draws.** In our code it means each screen has two separate functions:
`on_event()` (controller) and `draw()` (view).

Why it matters: when drawing and logic are mixed, every small design change
(move a label 3 pixels) risks breaking behaviour, and every behaviour change
risks breaking the picture. When they are separate, you can redesign the look
without touching logic, and test the logic without a display.

### 6.2 Rule number one: only the UI task draws

Only the UI task calls u8g2 functions for the main display. No other task ever
draws, not even "just a little icon". Other tasks send events; the UI task
decides what to show.

Every serious UI toolkit has this rule: Android ("only the main thread may touch
views"), Qt, iOS, LVGL (not thread-safe at all). The reason is simple: drawing
functions share one frame buffer and one bus. Two tasks drawing at the same
time produce garbage, and protecting every drawing call with a mutex is slow
and error-prone.

### 6.3 The event loop

The UI task is a loop: wait for an event, handle it, redraw if something
changed.

```c
static void ui_task(void *arg)
{
    (void)arg;
    display_main_init(&g_main);
    ui_push(&screen_home, NULL);
    apply_navigation();

    TickType_t last_tick = xTaskGetTickCount();

    for (;;) {
        ui_event_t ev;
        TickType_t wait = animation_running() ? pdMS_TO_TICKS(20) : pdMS_TO_TICKS(250);

        if (xQueueReceive(ui_queue, &ev, wait) == pdTRUE) {
            dispatch(&ev);
        }

        /* periodic tick, independent of how many events arrive */
        TickType_t now = xTaskGetTickCount();
        if ((now - last_tick) >= pdMS_TO_TICKS(1000)) {
            last_tick = now;
            ui_event_t tick = { .type = UI_EV_TICK };
            dispatch(&tick);
        }

        animation_step();          /* advance animations, marks dirty if needed */
        apply_navigation();        /* screen changes requested during dispatch  */

        if (dirty) {
            render();
            dirty = false;
        }
    }
}
```

Important points:

- The task sleeps inside `xQueueReceive()`, so it uses no CPU when nothing
  happens.
- **Redraw only when something changed** (the `dirty` flag). This saves CPU and
  bus time, and on battery it saves power.
- The tick does not depend on the queue timeout. If keys arrive constantly, the
  clock still updates once per second.
- While an animation runs, the loop wakes every 20 ms (50 frames per second);
  otherwise every 250 ms.

### 6.4 What a "screen" is

A screen is one full page of the interface: home (tiles), dialer, SMS list,
"incoming call", settings. In C we describe a screen as a struct of function
pointers. Other languages call this an "interface" or "virtual table".

```c
/* ui/screen.h */
typedef struct screen {
    const char *name;                                    /* for logs              */
    void (*on_enter)(void *ctx, const void *arg);        /* became visible (push) */
    void (*on_resume)(void *ctx);                        /* visible again (pop of the screen above) */
    void (*on_exit)(void *ctx);                          /* removed from the stack */
    bool (*on_event)(void *ctx, const ui_event_t *ev);   /* true = handled        */
    void (*draw)(void *ctx, u8g2_t *g);                  /* draw the content area */
    void *ctx;                                           /* this screen's state   */
    const char *softkey_left;                            /* e.g. "Select" or NULL */
    const char *softkey_right;                           /* e.g. "Back"  or NULL  */
    uint8_t flags;                                       /* UI_FLAG_FULLSCREEN... */
} screen_t;
```

Any function pointer can be NULL when the screen does not need it.

A complete small screen (system information):

```c
/* ui/screens/screen_system.c */
typedef struct {
    uint32_t free_heap;
    uint32_t min_heap;
    uint32_t uptime_s;
} system_ctx_t;

static system_ctx_t sys_ctx;              /* static: lives forever, no malloc */

static void refresh(system_ctx_t *s)
{
    s->free_heap = xPortGetFreeHeapSize();
    s->min_heap  = xPortGetMinimumEverFreeHeapSize();
    s->uptime_s  = xTaskGetTickCount() / configTICK_RATE_HZ;
}

static void sys_enter(void *ctx, const void *arg)
{
    (void)arg;
    refresh(ctx);
}

static bool sys_event(void *ctx, const ui_event_t *ev)
{
    if (ev->type == UI_EV_TICK) {
        refresh(ctx);
        ui_invalidate();                  /* "please redraw" */
        return true;
    }
    if (ev->type == UI_EV_KEY && ev->u.key.code == KEY_BACK) {
        ui_pop();
        return true;
    }
    return false;                         /* not handled: let the UI core decide */
}

static void sys_draw(void *ctx, u8g2_t *g)
{
    const system_ctx_t *s = ctx;
    char line[24];

    u8g2_SetFont(g, FONT_NORMAL);
    snprintf_(line, sizeof line, "Heap: %lu", (unsigned long)s->free_heap);
    u8g2_DrawUTF8(g, 2, CONTENT_Y + 10, line);
    snprintf_(line, sizeof line, "Min:  %lu", (unsigned long)s->min_heap);
    u8g2_DrawUTF8(g, 2, CONTENT_Y + 21, line);
    snprintf_(line, sizeof line, "Up:   %lus", (unsigned long)s->uptime_s);
    u8g2_DrawUTF8(g, 2, CONTENT_Y + 32, line);
}

const screen_t screen_system = {
    .name          = "system",
    .on_enter      = sys_enter,
    .on_event      = sys_event,
    .draw          = sys_draw,
    .ctx           = &sys_ctx,
    .softkey_right = STR_BACK,
};
```

Things to notice:

- The screen object itself is `const`, so it lives in flash. Only its state
  (`sys_ctx`) is in RAM.
- The state is `static` in the screen's file. No other file can touch it.
- `on_event` changes state and calls `ui_invalidate()`. `draw` only reads the
  state and draws.
- Why the `ctx` pointer, if the state is static anyway? Because then one piece
  of code can serve several screens. For example a generic "message box" screen
  or a generic "list" screen can be instantiated several times with different
  `ctx` structs.

### 6.5 Navigation: the screen stack

Phones navigate like a stack of cards. Opening a screen puts a card on top;
"Back" removes the top card and you see the one below, exactly as you left it.

```c
void ui_push(const screen_t *s, const void *arg);    /* open on top             */
void ui_pop(void);                                    /* back                    */
void ui_replace(const screen_t *s, const void *arg); /* swap the top screen     */
void ui_go_home(void);                                /* pop everything but home */
```

Example flow:

```
start:               [home]
OK on "Messages":    [home] [sms_list]
OK on an SMS:        [home] [sms_list] [sms_view]
incoming call:       [home] [sms_list] [sms_view] [incoming_call]   <- pushed by the system
call ended:          [home] [sms_list] [sms_view]                   <- user is back where they were
END key:             [home]                                         <- ui_go_home()
```

Screen lifecycle:

```
              ui_push(B)                          ui_pop()
[A visible] -------------> [A paused, B visible] -------------> [A visible]
             B.on_enter(arg)                       B.on_exit()
                                                   A.on_resume()
```

Implementation details that matter:

- **Fixed maximum depth** (for example 6). The stack is a static array of
  pointers. If a push would overflow, it is a bug: assert.
- **Deferred navigation.** `ui_push()` and `ui_pop()` do not change the stack
  immediately. They store a request, and the UI loop applies it after the current
  `on_event()` returns (`apply_navigation()` above). Otherwise a screen could be
  removed while its own function is still running, which leads to very confusing
  bugs.
- **Arguments.** `arg` passes a small value into `on_enter`, for example which
  SMS to open (an index, not a pointer to someone else's buffer). The screen
  copies what it needs into its own state.

### 6.6 Event bubbling and global keys

When a screen returns `false` from `on_event()`, the event goes to a global
handler in the UI core:

```c
static void dispatch(const ui_event_t *ev)
{
    const screen_t *s = ui_top();

    if (s->on_event != NULL && s->on_event(s->ctx, ev)) {
        return;                      /* the screen handled it */
    }
    global_event(ev);                /* defaults for the whole phone */
}
```

The global handler implements behaviour that is the same everywhere:

- END (red key): go home (later also: hang up if a call is active).
- BACK on a screen that did not handle it: `ui_pop()`.
- `UI_EV_TICK`: update the clock in the status bar.
- `UI_EV_MODEM` "incoming call": push the incoming call screen on top of
  anything.

This is a simplified version of a **hierarchical state machine** (see 6.14):
specific screens handle what they know, and everything else falls back to a
common parent.

### 6.7 Where each kind of UI state lives

This table is the core of "how the interface is stored":

| What | Example | Where it lives | Who may change it |
|---|---|---|---|
| Phone data (model) | signal, operator, call state, SMS list | inside services (modem, storage) | only the owning service task |
| UI copy of phone data | `ui_status_t`: bars, operator name, time, battery | `static` in `ui/ui_status.c` | UI task, when an event arrives |
| Screen view state | carousel index, list scroll, cursor, typed digits | `static` ctx struct in the screen's `.c` file | that screen only |
| Constant UI data | tile list, texts, icons, layout numbers | `static const` tables (flash) | nobody, read only |
| Navigation | screen stack | `static` in `ui/ui.c` | `ui_push`/`ui_pop` only |
| Settings | contrast, key sounds, sleep timeout | settings service (later saved to SD) | settings service; UI sends requests |

Three rules follow from the table:

1. **No global variables shared between files for UI state.** Each piece of
   state has one home and one owner.
2. **Constant data is data, not code.** Menus and tiles are tables, not long
   `if/else` chains (see 6.10).
3. **The UI keeps copies of model data, never pointers into another task's
   memory.** The other task can change or reuse its buffer at any moment.

### 6.8 Rendering: one frame

```c
static void render(void)
{
    const screen_t *s = ui_top();

    u8g2_ClearBuffer(&g_main);

    if ((s->flags & UI_FLAG_FULLSCREEN) == 0) {
        statusbar_draw(&g_main, &ui_status);
    }
    if (s->draw != NULL) {
        s->draw(s->ctx, &g_main);
    }
    softkeys_draw(&g_main, s->softkey_left, s->softkey_right);
    toast_draw(&g_main);                  /* short pop-up message on top, if any */

    u8g2_SendBuffer(&g_main);
}
```

The whole frame is redrawn from state every time. This is **immediate mode**
rendering: no object remembers what is on screen, the state is the only truth.
On a 128x64 monochrome display a full redraw plus sending takes a few
milliseconds, so there is no reason for anything more complex.

### 6.9 Layout and theme: all numbers in one place

```
x: 0                                                        127
   +--------------------------------------------------------+ y=0
   | [||||]  NO SIM                          12:34    [###] |   status bar, font 5x7
   +--------------------------------------------------------+ y=9 (line)
   |                                                        |
   |  [icon]          +------------+          [icon]        |   neighbours + selected tile
   |                  |   32x32    |                        |   y=11..42
   |                  |    ICON    |                        |
   |                  +------------+                        |
   |                     Messages                           |   label, font 6x10, y=44..53
   |               o   o   *   o   o   o   o                |   page dots, y=57..60
   +--------------------------------------------------------+ y=63

   other screens: the bottom 9 pixels show soft keys instead of dots:
   | Select                                            Back |   y=55..63
```

```c
/* ui/layout.h */
#define SCREEN_W        128
#define SCREEN_H        64

#define STATUSBAR_H     9                      /* y = 0..8, separator line at y = 9 */
#define CONTENT_Y       11
#define SOFTKEYS_H      9                      /* y = 55..63                        */
#define CONTENT_H       (SCREEN_H - CONTENT_Y - SOFTKEYS_H - 1)

#define TILE_ICON_SIZE  32
#define TILE_GAP        8

#define FONT_SMALL      u8g2_font_5x7_tf
#define FONT_NORMAL     u8g2_font_6x10_tf
#define FONT_BIG        u8g2_font_10x20_tf
```

No screen uses raw numbers like `51` or `u8g2_font_6x10_tf` directly. If you
change the status bar height or the font, you change one line. When the colour
display comes, the same header grows into a "theme" with colours.

### 6.10 The home screen: a carousel of tiles

The tile list is a constant table:

```c
typedef struct {
    const char     *label;       /* text under the icon           */
    const uint8_t  *icon_font;   /* u8g2 font that has the icon   */
    uint16_t        icon;        /* glyph code in that font       */
    const screen_t *screen;      /* what opens on OK              */
} tile_t;

static const tile_t tiles[] = {
    { STR_PHONE,    ICON_FONT_32, ICON_PHONE,    &screen_stub   },
    { STR_MESSAGES, ICON_FONT_32, ICON_MESSAGE,  &screen_stub   },
    { STR_CONTACTS, ICON_FONT_32, ICON_CONTACTS, &screen_stub   },
    { STR_MUSIC,    ICON_FONT_32, ICON_MUSIC,    &screen_stub   },
    { STR_FILES,    ICON_FONT_32, ICON_FOLDER,   &screen_stub   },
    { STR_SETTINGS, ICON_FONT_32, ICON_GEAR,     &screen_stub   },
    { STR_SYSTEM,   ICON_FONT_32, ICON_INFO,     &screen_system },
};
#define TILE_COUNT  (sizeof(tiles) / sizeof(tiles[0]))
```

Adding a tile = adding one line. In stage 2, `&screen_stub` for "Phone" becomes
`&screen_dialer`, and nothing else changes. This is called **data-driven UI**.

The home screen state is tiny:

```c
typedef struct {
    uint8_t index;        /* selected tile                                    */
    int16_t anim_offset;  /* pixels left to slide, 0 = no animation running  */
} home_ctx_t;
```

Key handling:

- RIGHT: `index = (index + 1) % TILE_COUNT;` start the slide animation.
- LEFT: `index = (index + TILE_COUNT - 1) % TILE_COUNT;` (wraps around).
- OK: `ui_push(tiles[index].screen, &tiles[index]);`
- Digit keys on the home screen: later open the dialer with that digit already
  typed, as on real phones.

Drawing: the selected tile in the centre inside a rounded frame
(`u8g2_DrawRFrame`), neighbour icons at the left and right edges, the label
under it (centred with `u8g2_GetUTF8Width()`), and a row of dots with the current
one filled.

### 6.11 Animations

An animation is just state that changes a bit every frame:

- On RIGHT: `anim_offset = TILE_ICON_SIZE + TILE_GAP;` (start shifted).
- Every 20 ms `animation_step()` reduces the offset, for example by half
  (`offset = offset / 2`, finished when 0). Halving gives a nice "ease-out"
  feeling: fast start, slow end.
- `draw()` adds the offset to all x positions.
- If a key arrives during an animation, finish it immediately (offset = 0) and
  start the next one. The UI must never feel slow because of an animation.

Keep animations short (100 - 200 ms). On monochrome OLEDs long animations look
blurry, and they waste CPU and power.

### 6.12 Widgets: reusable pieces

A widget is a small reusable UI element: a struct with its state, a draw
function and a key handler. Screens contain widgets.

| Widget | Purpose |
|---|---|
| status bar | signal, operator, time, battery, unread SMS icon |
| soft keys | labels for the two buttons under the display |
| carousel | the tile strip of the home screen |
| list | vertical menu with scrolling (settings, contacts, SMS) |
| text view | multi-line text with word wrap and scrolling (read an SMS) |
| number input | digits with a cursor (dialer, PIN) |
| toast | short message that disappears by itself ("SMS sent") |
| dialog | question with two choices ("Delete? Yes/No") |

Example: the list widget.

```c
typedef struct {
    /* where items come from: a callback, so the list can show 500 contacts
       stored on the SD card without loading them all into RAM */
    const char *(*get_item)(void *src, uint16_t i, char *buf, size_t buf_len);
    void     *src;
    uint16_t  count;
    uint16_t  selected;     /* highlighted item             */
    uint16_t  top;          /* first visible item (scroll)  */
    uint8_t   rows;         /* how many rows fit on screen  */
} list_widget_t;

bool list_on_key(list_widget_t *l, key_code_t key);   /* UP/DOWN, true if changed */
void list_draw(const list_widget_t *l, u8g2_t *g, int16_t x, int16_t y, int16_t w);
```

The `get_item` callback is a pattern called a **virtual list**: the list knows
only how many items exist and asks for the text of the visible ones while
drawing. Contacts, SMS and music files can all use the same widget, no matter
how many items there are.

Write each widget once, then every screen that needs a list just contains a
`list_widget_t`.

### 6.13 Getting data from other tasks into the UI

Two patterns, both without shared pointers:

**Push small news through events.** The modem service sends
`{UI_EV_MODEM, what = MODEM_SIGNAL, arg = 3}`. The UI updates its copy
(`ui_status.signal_bars = 3`) and calls `ui_invalidate()`.

**Notify, then pull a copy for big data.** The modem service sends
`{UI_EV_MODEM, what = MODEM_INFO_CHANGED}`. The UI calls
`modem_get_info(&copy)`, which copies the operator name and other fields under
a short lock inside the modem service. The UI then works with its own copy.

```c
/* the UI's own copy of the phone status */
typedef struct {
    int8_t  signal_bars;          /* -1 = no network, 0..4 */
    bool    sim_ready;
    char    operator_name[12];
    uint8_t battery_percent;
    uint8_t hour, minute;
    uint8_t unread_sms;
} ui_status_t;
```

**The UI never waits for a service.** Pressing CALL does not mean "call the
modem function and wait until the call is connected". It means:

1. send a request `modem_request_dial("+7...")` (copies the number into the
   modem task's queue and returns at once);
2. show the "Calling..." screen immediately;
3. later, events arrive: "alerting", "connected", "ended". The call screen
   reacts to them.

If the UI waited, the screen would freeze for seconds and keys would be lost.
This is called **asynchronous UI**, and every phone works this way.

### 6.14 Text and strings

- All user-visible strings live in one header, `ui/strings.h`:
  `#define STR_MESSAGES "Messages"`. No literal texts inside screens.
  For translations later, this becomes a table indexed by an enum,
  `tr(STR_MESSAGES)`, with one table per language.
- Use UTF-8 everywhere and draw text with `u8g2_DrawUTF8()` from day one.
  For Latin text it works exactly like `u8g2_DrawStr()`, and when Cyrillic comes
  (SMS in Russian arrive as UCS2 and will be converted to UTF-8), you only change
  the fonts.
- Long texts that do not fit: cut and add "..." (a helper function in the UI
  core), or scroll them horizontally on the selected item only.

### 6.15 Display sleep and OLED burn-in

OLED pixels age when they show the same picture for a long time (the status
bar would "burn in"). Real devices handle this:

- after 30 s without keys: lower the contrast (`u8g2_SetContrast()`);
- after 60 s: turn the display off (`u8g2_SetPowerSave(g, 1)`);
- the first key press only wakes the display and is not passed to the screen
  (so you do not open something by accident);
- incoming calls and SMS wake the display too.

### 6.16 How serious projects do UI

**MVC / MVP / MVVM.** As described in 6.1. In embedded UIs it usually becomes:
services own the model, screens are controllers, draw functions are views.
TouchGFX (the ST UI framework) generates exactly this structure:
Model - Presenter - View for every screen.

**State machines for navigation and behaviour.** Each screen is a state, keys
and events are transitions. Big systems use **hierarchical state machines
(HSM)**: states have parent states, and an event that a child does not handle
goes to the parent (like our bubbling to the global handler). The QP framework
and UML statecharts are built on this. Draw the screen graph on paper first:
boxes are screens, arrows are keys. If the drawing gets messy, the UI will be
messy too.

**Immediate mode vs retained mode.**

- Immediate mode (u8g2, our approach): every frame is drawn from scratch from
  the state. Simple, little RAM, no hidden state. Perfect for small monochrome
  screens.
- Retained mode (LVGL, TouchGFX, Qt): you create objects once (label, button,
  list), the library keeps them and redraws only the parts that changed
  ("dirty rectangles"). Needed for big colour screens, where a full redraw is
  too slow.

Our structure (screens with on_enter / on_event / draw and separate state)
moves to retained mode naturally: objects are created in `on_enter`, updated in
`on_event`, and `draw` disappears.

**Single UI thread.** See 6.2. Every serious toolkit has it.

**Resources are data, often generated.** Icons, fonts and texts are kept in
tables, often generated by tools from PNG files and translation files. Code
never contains drawn pixels by hand. With u8g2 the icon fonts and `u8g2_DrawXBM`
cover this.

**Develop the UI on the PC (simulator).** Because ui/ does not include STM32
headers, the same screen code can be compiled for Linux with u8g2's SDL output
(see the `sys/sdl` folder in the u8g2 repository): the PC keyboard produces key
events, a window shows the 128x64 picture. Changes take seconds instead of a
flash cycle. Many companies develop the whole UI this way and touch the real
device only at the end.

**Screenshots and golden-image tests.** u8g2 can print the frame buffer as a PBM
image through a text callback (`u8g2_WriteBufferPBM()`). A console command
`:shot` prints it over UART, and you save it as a `.pbm` file you can open in
any image viewer. Great for bug reports and documentation. In automated tests
on the PC, each screen is rendered and compared with a saved reference image; if
a pixel changed, the test fails.

**Design for the smallest screen and the worst case.** Check every screen with
the longest possible operator name, the longest contact name, 0 and 999 SMS, no
SIM, no network. Most UI bugs are "the text did not fit".


## 7. Input and the UART console

### 7.1 Key codes

```c
typedef enum {
    KEY_NONE = 0,
    KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN,
    KEY_OK, KEY_BACK,
    KEY_CALL, KEY_END,
    KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
    KEY_STAR, KEY_HASH,
} key_code_t;

typedef enum { KEY_PRESS, KEY_LONG, KEY_REPEAT } key_action_t;

/* services/input.c: the only way to deliver a key to the UI */
void input_post_key(key_code_t code, key_action_t action);
```

### 7.2 Console "key mode" (default)

In key mode, the console works like the future keypad. Nothing is echoed; each
key becomes an event and a log line.

| Terminal key | Bytes sent by the terminal | Phone key |
|---|---|---|
| Left arrow | ESC [ D | KEY_LEFT |
| Right arrow | ESC [ C | KEY_RIGHT |
| Up arrow | ESC [ A | KEY_UP |
| Down arrow | ESC [ B | KEY_DOWN |
| Enter | CR (0x0D) | KEY_OK |
| Backspace | DEL (0x7F) or BS (0x08) | KEY_BACK |
| 0 .. 9, *, # | the character | KEY_0 .. KEY_9, KEY_STAR, KEY_HASH |
| c | 'c' | KEY_CALL (green key) |
| e | 'e' | KEY_END (red key) |
| : | ':' | switch to command mode |

Arrow keys send three bytes, so the console needs a tiny state machine:

```
          ESC (0x1B)          '[' or 'O'            'A' 'B' 'C' 'D'
 NORMAL -------------> ESC -------------> CSI -------------------------> emit arrow,
   ^                    |                  |                              back to NORMAL
   |    anything else   |   anything else  |
   +--------------------+------------------+  (drop it, back to NORMAL)
```

Some terminals send `ESC O A` instead of `ESC [ A` (the "application cursor"
mode), so accept both `[` and `O`.

### 7.3 Command mode

`:` switches to command mode: the console shows a prompt, echoes typed
characters, Backspace deletes, Enter executes, ESC cancels. After the command,
it goes back to key mode.

Commands are a table, not a chain of `if (strcmp(...))`:

```c
typedef struct {
    const char *name;
    const char *help;
    void (*handler)(int argc, char *argv[]);
} console_cmd_t;

static const console_cmd_t commands[] = {
    { "help",     "list commands",                      cmd_help     },
    { "heap",     "free heap now and minimum ever",     cmd_heap     },
    { "tasks",    "tasks: state, priority, stack left", cmd_tasks    },
    { "uptime",   "time since boot",                    cmd_uptime   },
    { "loglevel", "loglevel d|i|w|e",                   cmd_loglevel },
    { "logspam",  "logspam N: stress the logger",       cmd_logspam  },
    { "key",      "key <name>: inject a key",           cmd_key      },
    { "shot",     "print the main screen as PBM",       cmd_shot     },
    { "errors",   "driver error counters",              cmd_errors   },
    { "reboot",   "software reset",                     cmd_reboot   },
};
```

The line is split into words in place (spaces become `'\0'`), which gives
`argc`/`argv` like a tiny shell. `help` simply walks the table. In stage 2 you
add one line: `{ "at", "at <command>: send to modem", cmd_at }`, which is
extremely useful for learning the modem.

`cmd_tasks` uses `uxTaskGetSystemState()` (needs `configUSE_TRACE_FACILITY 1`)
and prints for each task: name, state, priority and the stack high-water mark.

### 7.4 Later: the real keypad

When the keypad arrives, a keypad driver calls the same `input_post_key()`.
Things a keypad driver must handle:

- **Debouncing:** a mechanical contact bounces for a few milliseconds. Scan
  every 10 ms and accept a change only when it is stable for 2-3 scans.
- **Long press:** held longer than about 800 ms -> `KEY_LONG` (for example a
  long END turns the phone off).
- **Auto-repeat:** held longer -> `KEY_REPEAT` every 150 ms (fast scrolling).
- **Ghosting** in key matrices: pressing three keys can make a fourth appear
  pressed. Diodes in the matrix or a keypad controller chip solve it.

A keypad controller like TCA8418 (I2C) does scanning, debouncing and buffering
in hardware and raises an interrupt pin. It saves about 9 GPIO pins, which are
scarce on the Black Pill.

### 7.5 How serious projects do consoles

- Almost every professional device has a hidden service console on a UART:
  U-Boot, Zephyr shell, FreeRTOS+CLI, the AT-style test interfaces in modems.
  Factories use it for production tests, support engineers for diagnostics.
- Commands are registered in tables, each with help text, so the console
  documents itself.
- Commands do not do the work themselves; they call the same service functions
  the UI uses. So the console tests the real code paths.
- In products, the console is often disabled or protected in release builds,
  because it is a security risk.


## 8. Logging to the debug display

### 8.1 API

```c
typedef enum { LOG_DEBUG, LOG_INFO, LOG_WARN, LOG_ERROR } log_level_t;

void log_init(void);    /* create the queue: call BEFORE the scheduler starts       */
void log_start(void);   /* create the log task                                      */
void log_set_level(log_level_t lvl);
void log_write(log_level_t lvl, const char *tag, const char *fmt, ...)
        __attribute__((format(printf, 3, 4)));   /* the compiler checks the format */
void log_panic(const char *text);                 /* crash path: direct UART, no RTOS */

#define LOGD(tag, ...)  log_write(LOG_DEBUG, (tag), __VA_ARGS__)
#define LOGI(tag, ...)  log_write(LOG_INFO,  (tag), __VA_ARGS__)
#define LOGW(tag, ...)  log_write(LOG_WARN,  (tag), __VA_ARGS__)
#define LOGE(tag, ...)  log_write(LOG_ERROR, (tag), __VA_ARGS__)
```

Usage:

```c
LOGI("ui", "push %s (depth %u)", s->name, depth);
LOGE("i2c", "write to 0x%02X failed: %d", addr, status);
```

The tag tells which module wrote the line. Keep tags short (up to 5 letters):
"ui", "in", "con", "i2c", "spi", "modem", "sd".

Because the queue is created in `log_init()` before the scheduler starts, you
can log during initialization. The records simply wait in the queue until the
log task runs.

### 8.2 What happens inside `log_write()`

```c
typedef struct {
    uint32_t time_ms;
    uint8_t  level;
    char     tag[7];
    char     text[52];
} log_record_t;                     /* 64 bytes */

void log_write(log_level_t lvl, const char *tag, const char *fmt, ...)
{
    if (lvl < current_level) {
        return;                     /* filtered out, cheap */
    }
    log_record_t rec;
    rec.time_ms = now_ms();
    rec.level   = (uint8_t)lvl;
    strncpy(rec.tag, tag, sizeof rec.tag - 1);
    rec.tag[sizeof rec.tag - 1] = '\0';

    va_list ap;
    va_start(ap, fmt);
    vsnprintf_(rec.text, sizeof rec.text, fmt, ap);   /* never overflows */
    va_end(ap);

    if (xQueueSend(log_queue, &rec, 0) != pdTRUE) {    /* timeout 0: never wait */
        taskENTER_CRITICAL();                          /* "dropped++" is read-modify-write, */
        dropped++;                                     /* two tasks could collide without   */
        taskEXIT_CRITICAL();                           /* this tiny critical section        */
    }
}
```

- Formatting happens in the caller's task, so every task that logs needs about
  200-300 bytes of extra stack for it.
- A FreeRTOS queue is safe with many senders, so all tasks can log.
- `vsnprintf_` comes from a small standalone printf library
  (https://github.com/eyalroz/printf, two files, put in `sources/deps/printf/`). It does
  not use `malloc` and is safe to call from several tasks. The library expects
  a `putchar_()` function to exist; provide one (it can write to UART or do
  nothing).
- **Do not call `log_write()` from interrupts.** Formatting is too slow for an
  ISR. Interrupts increment counters or set flags, and tasks log them.

### 8.3 The log task

```
init u8g2 for the debug display, init u8log (32 x 10 characters, font 4x6)
loop:
    wait for a record (timeout = time until the next allowed redraw, or forever)
    repeat while the queue has records (do not wait):
        build the short line:  "I ui: push sms_list"
        u8log_WriteString(&dbg_log, line)          -> text buffer of the screen
        build the long line:   "[    12.345] I ui: push sms_list\r\n"
        uart1_write(long line)
    if dropped != 0: print "!dropped N" the same way, reset the counter
    if the text changed and at least 50 ms passed since the last redraw:
        u8g2_ClearBuffer; u8g2_DrawLog(&g_dbg, x, y, &dbg_log); u8g2_SendBuffer
        if last_i2c_status != OK: report it over UART only, try re-init later
```

Why the 50 ms limit: a burst of 30 log lines would otherwise cause 30 full
redraws of 23 ms each, almost 0.7 seconds of I2C traffic. With the limit, the
burst becomes one or two redraws. The text on the screen is the same; you just
skip pictures that nobody could read anyway.

u8log details:

```c
static u8log_t dbg_log;
static uint8_t dbg_log_buf[32 * 10];          /* columns x lines */

static void u8log_nop(u8log_t *l) { (void)l; }

u8log_Init(&dbg_log, 32, 10, dbg_log_buf);
u8log_SetCallback(&dbg_log, u8log_nop, NULL); /* we redraw ourselves, rate-limited */
```

Set the font (`u8g2_SetFont(&g_dbg, u8g2_font_4x6_tf)`) before
`u8g2_DrawLog()`. Adjust x/y after the first test so the top line is fully
visible.

On the small screen, skip the timestamp (it does not fit) and use one letter for
the level: `D`, `I`, `W`, `E`. On the UART, print the full line. Optional:
colour errors red in the terminal with ANSI codes (`ESC[31m` ... `ESC[0m`).

### 8.4 The panic path

When something fatal happens (HardFault, failed assert, stack overflow),
interrupts may be off, the scheduler may be broken, and the log queue may never
be read again. `log_panic()` therefore:

1. disables interrupts;
2. writes the text directly into the USART1 data register, waiting on the `TXE`
   flag by polling (no mutex, no queue, no FreeRTOS);
3. returns to the fault handler, which then blinks the LED fast forever (or
   resets the MCU in release builds).

`configASSERT()` should call a function `assert_failed(__FILE__, __LINE__)` that
prints the file and line through the panic path and then executes `bkpt`, so the
debugger stops exactly there.

### 8.5 How serious projects do logging

- **Levels and tags** (as above) are universal: Android logcat, Zephyr, ESP-IDF
  all use them.
- **Two filters.** A compile-time level removes debug logs from release builds
  completely (the macros expand to nothing, so no flash and no CPU). A run-time
  level (`:loglevel`) lets you get more detail without reflashing.
- **Never block, count losses.** Exactly our approach. A logger that blocks
  changes the timing of the system and can hide or create bugs.
- **Deferred and binary logging.** Formatting text costs CPU, stack and flash
  (every format string is stored in flash). Advanced systems store only a
  message ID and raw numbers, and a PC tool turns them back into text: Zephyr
  deferred logging, Trice, defmt (Rust), SEGGER RTT and SystemView. For this
  project, text logging is fine; just know that this exists.
- **Crash log that survives a reset.** Keep the last few log lines in a RAM area
  that the startup code does not clear (a `.noinit` section in the linker
  script). After a watchdog reset or a crash, the firmware prints the
  "previous life" log at boot. This is how many products find rare field bugs.
- **Rate limiting.** If the same message repeats 1000 times per second, print it
  once and later "repeated 999 times".
- **Log state changes, not loops.** Good: "registered in network", "call
  connected", "SD mounted", every error with its code. Bad: "loop iteration"
  every millisecond. A log should read like a story of what the device did.


## 9. FreeRTOS configuration

The file is `sources/bsp/blackpill_f411/config/FreeRTOSConfig.h`. **Done.** It has
only options that are mandatory, differ from the kernel default, or are our own
decision. The reasons:

| Setting | Value | Why |
|---|---|---|
| `configTICK_RATE_HZ` | 1000 | 1 ms resolution. With 100 Hz `pdMS_TO_TICKS(5)` is 0, so there is no delay at all |
| `configUSE_PORT_OPTIMISED_TASK_SELECTION` | 1 | Cortex-M4 finds the highest ready priority with one instruction (CLZ) |
| `configUSE_TICKLESS_IDLE` | 0 | sleep disturbs the debugger; turn it on when working on power saving |
| `configMAX_PRIORITIES` | 7 | idle is 0, timers are 6, the plan is in architecture.md, 4.2 |
| `configMINIMAL_STACK_SIZE` | 128 words | the idle task and very simple tasks such as blink |
| `configTIMER_TASK_STACK_DEPTH` | 256 words | timer callbacks may log |
| `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY` | 5 | interrupts 5..15 may call `...FromISR`, 0..4 may not (architecture.md, 4.6) |
| `configTOTAL_HEAP_SIZE` | 32 KB | stacks of all planned tasks take about 18 KB, plus queues and buffers |
| `configCHECK_FOR_STACK_OVERFLOW` | 2 | without it an overflow silently damages other memory |
| `configUSE_MALLOC_FAILED_HOOK` | 1 | without it `xTaskCreate()` can fail and nobody notices |
| `configASSERT(x)` | `assert_failed(__FILE__, __LINE__)` | a bare `bkpt` without a debugger ends in a silent HardFault |
| `configUSE_TRACE_FACILITY` | 1 | `uxTaskGetSystemState()` for `:tasks` |
| `configQUEUE_REGISTRY_SIZE` | 8 | the debugger can show queues by name |
| `configENABLE_BACKWARD_COMPATIBILITY` | 0 | old API names are not used |
| `INCLUDE_vTaskSuspend` | 1 | without it `portMAX_DELAY` does not wait forever |

Not enabled on purpose: `vTaskDelete` (tasks live forever, architecture.md, chapter 7),
recursive mutexes, counting semaphores, queue sets. If a function is missing, the
build says `undefined reference` or `implicit declaration`: turn on its option in
the config.

The hooks are in `sources/app/src/hooks.c`. For now all of them call `panic()`:
interrupts off, the LED toggles every 100 ms. To see the reason, stop the debugger
there and look at the call stack.

Still to do: in the LL `CMakeLists.txt`, enable `stm32f4xx_ll_spi.c` (and
`stm32f4xx_ll_dma.c` for later).

In `board_init()`, call `NVIC_SetPriorityGrouping(0)` before enabling any interrupt.


## 10. Tasks of stage 1 and stack sizing

| Task | Priority | Stack (words) | Created in |
|---|---|---|---|
| console | 3 | 384 | `console_start()` |
| ui | 2 | 512 | `ui_start()` |
| log | 1 | 384 | `log_start()` |
| blink | 1 | 128 | `main()` |

The demo tasks `on_off` and `logger` from the current `main.c` are removed.

Stack sizing method used in real projects:

1. Start generous (the numbers above).
2. Use every feature: open every screen, run every console command, flood the
   logger.
3. Run `:tasks` and look at the high-water mark (the minimum free stack ever).
4. New size = used + 25..50 % margin. Never cut to zero margin: some rare path
   (an error message with long formatting) may need more.
5. Keep `configCHECK_FOR_STACK_OVERFLOW 2` so a mistake is caught, not silent.

New `main()` order:

```c
int main(void)
{
    if (ERROR_OK != board_init()) /* pins, 96 MHz, DWT, UART1, I2C1, SPI1     */
        panic();                  /* fast LED blinking                        */
    log_init();                   /* log queue exists, LOGI() can be used now */
    LOGI("boot", "reset reason: %s", reset_reason_str());

    ui_queue_init();
    log_start();                  /* task: owns the debug display */
    console_start();              /* task: UART RX, keys, commands */
    ui_start();                   /* task: owns the main display  */
    xTaskCreate(blink, "blink", 128, NULL, 1, NULL);

    vTaskStartScheduler();        /* never returns if the heap is big enough */
    log_panic("scheduler did not start");
    for (;;) {}
}
```


## 11. Implementation order

Each step ends with something you can see. Commit after each step.

1. **Fix I2C**: 400 kHz, timeouts, NACK, bus recovery. *Check:* the existing
   on/off demo blinks the debug display fast instead of slowly.
2. **Restructure folders** into `bsp/`, `services/`, `ui/`; add `ErrorCode` and
   the pin table. **Done.** *Check:* builds and behaves exactly as before.
3. **FreeRTOS config, hooks, HardFault handler, panic UART, reset reason.**
   *Check:* deliberately overflow a stack in a test task and see the message.
4. **printf library + logger to UART only.** *Check:* boot lines with
   timestamps in the terminal.
5. **u8g2 + I2C port, log task draws on the debug OLED.** *Check:* the same
   lines on the small display; `:logspam` later shows "!dropped".
6. **USART1 RX interrupt + console key mode.** *Check:* arrow keys produce
   "key RIGHT" log lines.
7. **Command mode** with `help`, `heap`, `tasks`, `uptime`, `loglevel`,
   `logspam`, `reboot`. *Check:* every command answers.
8. **SPI1 + u8g2 SPI port.** *Check:* "Hello" on the main display.
9. **UI core**: UI task, event queue, screen stack, render, status bar, soft
   keys. *Check:* a test screen reacts to keys.
10. **Home carousel, stub screen, system screen.** *Check:* full navigation works.
11. **Polish**: slide animation, `:shot`, display sleep, final stack sizes.


## 12. Test checklist

- [ ] Cold boot 10 times in a row: both displays always start.
- [ ] Every tile opens and BACK returns to the same tile.
- [ ] Holding an arrow key in the terminal (auto-repeat, about 30 keys/s): no
      lost keys, no freezes, carousel ends on the right tile.
- [ ] `:logspam 500`: UI stays smooth, "!dropped N" appears, nothing hangs.
- [ ] `:tasks`: every task has at least 25 % stack left after using all features.
- [ ] `:heap`: minimum-ever free heap is stable after 10 minutes of use.
- [ ] Unplug the debug display while running: errors over UART, the UI works;
      plug it back: logging recovers (after re-init).
- [ ] Unplug the main display: the system keeps running. (SPI has no
      acknowledge, so the MCU cannot notice a missing SPI display; no errors
      are expected here, unlike I2C.)
- [ ] Leave it running overnight: in the morning it still reacts, uptime is
      correct, the heap minimum did not move.
