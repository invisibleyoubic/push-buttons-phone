# Stage 4: SD card, files and music

See [architecture.md](architecture.md) for the general rules. Sound output comes
from [stage 3](stage-3-speaker-microphone.md) (path B, I2S).

## Goal

The phone reads and writes files on a microSD card: music, contacts, saved SMS,
logs and other user files. It can play music from the card.

## Steps

1. Find and buy an SD card module.
2. Integrate it (wiring, SPI driver, file system).
3. Read files from the SD card.
4. Write files to the SD card.
5. Play music.


## 1. Hardware

- **Module:** a simple microSD breakout for 3.3 V. Many cheap modules are made
  for 5 V Arduino boards: they have a voltage regulator and a level shifter
  chip (often 74LVC125) that keeps the MISO line driven even when the card is
  not selected. That breaks a shared SPI bus and sometimes the card itself.
  Either take a module without the level shifter, or keep the SD card on its own
  SPI bus (which we do anyway).
- **Wiring:** SPI2: PB13 SCK, PB14 MISO, PB15 MOSI, PB12 CS.
- **Pull-ups:** about 10 kOhm from MISO and CS to 3.3 V (your resistors are
  useful here), unless the module already has them.
- **Power:** SD cards draw current peaks of about 100 mA while writing. Put
  100 nF plus 10 uF close to the card holder.
- **Card detect:** if the holder has a "card detect" switch, connect it to a
  free GPIO (for example PA8) to know when the card is inserted or removed.


## 2. Software

### 2.1 Layers

```
storage service (task)      : requests from UI/other services, owns the card
FatFs (sources/deps/fatfs)  : FAT32 file system: files, folders, names
diskio.c (drivers/)         : "read sector N", "write sector N" for FatFs
sdcard_spi.c (drivers/)     : SD card protocol over SPI: init, read/write blocks
spi2.c (bsp/)               : bytes over SPI2, later with DMA
```

- **FatFs** by ChaN (http://elm-chan.org/fsw/ff/) is the standard small FAT
  library used in a huge number of products. It needs only a few functions from
  you: `disk_initialize`, `disk_status`, `disk_read`, `disk_write`,
  `disk_ioctl`.
- **SD over SPI:** the card starts in a slow mode. Initialization must run at
  400 kHz or less (commands CMD0, CMD8, ACMD41, CMD58), then the clock can go up
  (SPI2 is on APB1 = 48 MHz, so up to 24 MHz). Data moves in 512-byte blocks.
- Settings in `ffconf.h`: long file names (`FF_USE_LFN`), code page for names
  (Latin first; Cyrillic names later), read-only or read-write.

### 2.2 Folders on the card

Keep a fixed layout, readable on a PC:

```
/music/          mp3 and wav files
/contacts.csv    name;number, one contact per line
/sms/            saved messages, one file per conversation or per month
/logs/           log files from the phone
/settings.txt    key=value settings
```

Plain text formats (CSV, key=value) let you edit and check the data on the PC.


## 3. Music

1. **WAV first.** A WAV file is a short header plus raw samples. Parse the
   header (sample rate, channels, bits), then send the samples to the audio task.
   This proves that the whole chain works: card -> storage -> audio -> I2S ->
   speaker.
2. **Then MP3.** Use a ready fixed-point decoder made for microcontrollers, for
   example the Helix MP3 decoder. On a Cortex-M4 at 96 MHz it uses a fraction of
   the CPU and about 25 - 35 KB of RAM.
3. **Player UI:** a list of files in `/music` (the "virtual list" widget from
   stage 1), play/pause, next/previous, volume.

Data flow while playing:

```
storage task: reads 4 KB chunks from the file --> stream buffer (8-16 KB)
audio task:   takes data from the stream buffer --> decodes --> DMA ping-pong --> I2S
```

The stream buffer absorbs the moments when the SD card is slow (cards sometimes
pause for tens of milliseconds while writing). If it ever runs empty, the music
stutters, so the storage task keeps it filled ahead of time.


## 4. How serious projects do it

### 4.1 One owner for the card

FatFs can be made thread-safe (`FF_FS_REENTRANT` with FreeRTOS mutexes), but the
simpler and more robust way is the same as for the modem: the storage task owns
the card, other parts send requests ("load contacts", "append this SMS", "open
this song for streaming") and get results as events.

### 4.2 Never lose data on power loss

A battery device can lose power at any moment. Professional firmware writes
files so that a power cut never leaves a broken file:

- **Write to a temporary file, then rename.** Write `contacts.tmp`, close it,
  delete `contacts.csv`, rename `contacts.tmp` to `contacts.csv`. At any moment
  at least one complete version exists.
- **`f_sync()`** after important writes, so data does not stay only in RAM
  buffers.
- **Append-only logs:** add lines to the end of a file, never rewrite the
  middle.
- Embedded file systems made for power-safety (littlefs, for example) exist for
  internal flash; for SD cards that a PC must read, FAT plus careful writing is
  the usual choice.

### 4.3 The card is removable and can fail

- Handle "no card", "card removed while playing", "card full", "file system
  damaged" as normal errors: show a message, keep the phone working.
- After the card comes back, initialize and mount it again.
- Check every FatFs return code and log it.

### 4.4 Write less often

SD cards have internal wear leveling, but they still wear out, and every write
costs time and power. Collect small changes in RAM and write them in batches
(for example the log file once per 10 seconds or 4 KB), instead of rewriting a
file on every key press.

### 4.5 Faster later: DMA

The first SD driver can use polling SPI. When music needs more speed or the CPU
needs to be free, move the SPI2 transfers to DMA (same API, see the driver levels
in stage 1).
