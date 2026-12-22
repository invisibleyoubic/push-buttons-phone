# Stage 2: LTE modem - network, calls and SMS

See [architecture.md](architecture.md) for the general rules. Mobile internet is
not part of this stage.

## Goal

The phone registers in the mobile network, makes and receives calls, sends and
receives SMS. Everything is controlled from the UI (and from the UART console).

## Steps

1. Find and buy an LTE module.
2. Learn to use it: talk to it directly from the PC.
3. Connect it to the STM32.
4. Network: registration, find out who we are in the network, send commands to
   the operator (balance and similar requests).
5. Make a call.
6. Receive an SMS.
7. Send an SMS.
8. Receive a call.


## 1. Choosing the module

Check these points before buying:

- **Voice support.** Not every LTE module can make calls. Modules made for
  IoT (LTE Cat-M / NB-IoT, for example SIM7000 or SIM7080) usually cannot. Look
  for LTE Cat-1 or Cat-4 modules where the datasheet says "voice", for example
  the SIMCom A7670 or SIM7600 families, or Quectel EC2x. Check the exact variant:
  the same family has versions with and without voice.
- **Fallback to 2G/3G.** Calls over LTE need VoLTE, and operators often do not
  enable VoLTE for unknown, self-made devices. A module that can fall back to
  2G (GSM) for calls works wherever your operator still runs 2G. Check which
  networks your operator has in your area.
- **Frequency bands** of your country and operator (module names often have a
  region letter, like "E" for Europe/Asia). Compare with your operator's LTE bands.
- **Audio.** Best: analog microphone and speaker pins (the module has its own
  audio codec), and a breakout board that brings them out (some boards even
  have a 3.5 mm headset jack). Then call audio does not involve the STM32 at
  all. A digital PCM interface needs an extra codec chip.
- **The board:** SIM holder (nano or micro), antenna connector and an antenna in
  the kit, power input, level shifters.
- **UART voltage:** many modules use 1.8 V or 2.8 V logic. The STM32 uses 3.3 V.
  Either the board has level shifters or you need them.
- **Documentation:** the "AT command manual" and the "hardware design guide"
  must be available. Without them you will guess a lot.


## 2. Power: the most common reason for failure

A modem draws short peaks of up to 2 A while it transmits (especially in 2G).
If the supply cannot deliver them, the voltage drops and the modem resets in the
middle of registration or right when a call starts. It looks like a software
bug, but it is not.

- Supply 3.8 - 4.2 V from a Li-ion cell or a DC-DC converter rated 3 A or more.
- **Never** power the modem from the Black Pill 3.3 V pin or from a USB-UART
  adapter.
- Short and thick power wires.
- A big low-ESR capacitor close to the modem power pins: 470 - 1000 uF, plus a
  100 nF ceramic one. Small capacitors (10 pF, 33 pF) next to them filter
  radio-frequency noise; hardware design guides recommend them, so your 10 pF
  capacitors finally have a job.
- Common ground between the modem, the STM32 and the USB-UART adapter.

Signs of bad power: the module restarts by itself, "UNDER-VOLTAGE" messages,
the STM32 resets when a call starts (brown-out).


## 3. Learning from the PC

Connect the module UART to the second USB-UART adapter (mind the voltage
levels), open a terminal and type commands. Every command ends with Enter (CR).

| Command | What it does |
|---|---|
| `AT` | "are you alive?" -> `OK` |
| `ATE0` / `ATE1` | echo off / on |
| `AT+CMEE=2` | readable error texts instead of numbers |
| `AT+CPIN?` | SIM state: `READY`, or a PIN is needed |
| `AT+CSQ` | signal quality: 0..31, 99 = unknown |
| `AT+CREG?` / `AT+CEREG?` | registered in 2G/3G / LTE? (1 = home network, 5 = roaming) |
| `AT+COPS?` | which operator |
| `AT+CNUM` | own number (often empty, depends on the SIM) |
| `AT+CUSD=1,"*100#",15` | USSD request to the operator (balance etc.) |
| `ATD+79001234567;` | voice call (the `;` means voice) |
| `ATA` / `ATH` | answer / hang up |
| `AT+CLIP=1` | show the caller number when a call comes in |
| `AT+CLCC` | list current calls and their states |
| `AT+CMGF=1` | SMS text mode |
| `AT+CNMI=2,1` | report new SMS with `+CMTI` |
| `AT+CMGS="+7900..."` | send an SMS: wait for `>`, type the text, finish with Ctrl+Z |
| `AT+CMGR=n` / `AT+CMGD=n` | read / delete SMS number n |

Answers end with a **final result**: `OK`, `ERROR`, `+CME ERROR: ...` or
`+CMS ERROR: ...`. Besides answers, the modem sends messages on its own at any
moment: `RING`, `+CLIP: ...`, `+CMTI: ...`, `NO CARRIER`, `BUSY`. They are called
**URCs** (unsolicited result codes). Exact commands differ a bit between vendors;
the AT manual of your module is the reference.


## 4. Connecting to the STM32

| Signal | STM32 | Note |
|---|---|---|
| Modem TX -> STM32 RX | PA3 (USART2 RX) | through a level shifter if needed |
| STM32 TX -> modem RX | PA2 (USART2 TX) | |
| PWRKEY | PB8 | usually through a transistor; a pulse turns the modem on/off |
| RI (ring indicator) | PB9 | goes active on a call or SMS; can wake the MCU |
| GND | G | common ground |

Add `:at <command>` to the console: it sends the command to the modem and prints
the answer. Then you can repeat everything from chapter 3 through the STM32.


## 5. How serious projects do it

### 5.1 The modem task owns the modem

Only the modem task talks to USART2. The UI and the console never send AT
commands themselves; they send requests ("dial this number", "send this SMS",
"run this raw AT command") into the modem task's queue and get results back as
events. This keeps the strict "one command at a time" order that modems need.

### 5.2 Bytes -> lines -> meaning

The receive interrupt puts bytes into a stream buffer (like the console in
stage 1; later DMA with the "idle line" interrupt). The modem task cuts the
stream into lines at CR/LF. Every line is then either:

- part of the answer to the command we are waiting for, or
- a URC that must be dispatched (`RING`, `+CMTI`, ...).

One special case: after `AT+CMGS` the modem sends `> ` without a line end, and
waits for the text. The parser must recognize this prompt.

### 5.3 The AT command engine

The heart of the modem service. It sends one command, collects the answer lines
and waits for the final result, always with a timeout:

```c
typedef struct {
    const char *cmd;          /* "AT+CSQ"                                   */
    uint32_t    timeout_ms;   /* differs per command!                       */
    char       *resp;         /* where to copy intermediate lines (or NULL) */
    size_t      resp_len;
} at_request_t;

ErrorCode at_exec(const at_request_t *req);  /* OK, ERROR, TIMEOUT, CME error */
```

Timeouts differ a lot: `AT` answers in milliseconds, `AT+CMGS` can take up to a
minute, an operator search (`AT+COPS=?`) can take minutes. Keep them in a table.

While waiting, URC lines can arrive in the middle of an answer. The engine must
recognize them by their prefix and dispatch them separately, not mix them into
the answer.

### 5.4 State machines

Write the modem and the call as explicit state machines (an `enum` for the
state and a `switch` for events), not as a sequence of `if`s spread over the
code.

Modem lifecycle:

```
OFF -> POWERING_ON -> INIT (echo off, errors on, CLIP, CNMI)
    -> WAIT_SIM -> SEARCHING -> REGISTERED <-> (lost network) SEARCHING
any state + no answer 3 times -> RECOVERY (power cycle) -> POWERING_ON
```

Call:

```
IDLE --dial--> DIALING --> ALERTING (it rings at the other side) --> ACTIVE --> IDLE
IDLE --RING + CLIP--> INCOMING --ATA--> ACTIVE
                               --ATH--> IDLE
any --NO CARRIER / BUSY / NO ANSWER--> IDLE
```

Every transition sends an event to the UI and writes a log line. The UI draws
the call screens purely from these states.

### 5.5 Supervision and recovery

- A periodic check (for example `AT` every 30 s and `AT+CSQ` for the status
  bar), using a software timer that sends a request to the modem task.
- After several failed answers: power-cycle with PWRKEY, run INIT again.
- Log every AT line with its direction: `> AT+CSQ`, `< +CSQ: 18,99`. When
  something goes wrong, this log tells the whole story.

### 5.6 Develop before the module arrives

Connect USART2 of the STM32 to the second USB-UART adapter. Now you are the
modem: you see the commands the STM32 sends and type the answers (`OK`,
`RING`, `+CMTI: "SM",3`). A small Python script with `pyserial` can do this
automatically and test error cases that are hard to produce with a real modem
(no answer, garbage, very slow answers). Professional teams call this a
**simulator** or **fake device**, and they use it in automated tests.

### 5.7 SMS text encodings

- Latin text: text mode with `AT+CSCS="GSM"` is the easiest start.
- Cyrillic: SMS use UCS2 (16-bit characters). In text mode with
  `AT+CSCS="UCS2"` the text comes as hex digits (`041F0440...`), which you
  convert to UTF-8 for display. Professional firmware often uses **PDU mode**
  (raw binary SMS), which also covers long multi-part SMS. Do it later.
- One SMS holds 160 Latin or 70 Cyrillic characters. Longer texts are split
  into parts.

### 5.8 Where the data goes

The modem's SIM card has room for only a few SMS. Read new SMS, give them to the
storage service (RAM first, the SD card after stage 4), then delete them from
the SIM so it never becomes full.
