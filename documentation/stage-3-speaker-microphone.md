# Stage 3: speaker and microphone

See [architecture.md](architecture.md) for the general rules.

## Goal

You can talk during a call (microphone and speaker work), and the phone can
make its own sounds: ringtone, key beeps, notification sounds.

## Steps

1. Find and buy a speaker and a microphone (and an amplifier, if needed).
2. Integrate the speaker.
3. Integrate the microphone.


## 1. Two different sound paths

This is the most important thing to understand before buying anything.

```
Path A: call audio (handled by the modem)

   microphone --> modem MIC pins --> modem codec --> network
   network --> modem codec --> modem SPK pins --> earpiece / speaker

Path B: sounds made by the phone itself (handled by the STM32)

   STM32 (I2S + DMA) --> I2S amplifier or DAC --> loudspeaker / headphones
```

- **Path A** does not involve the STM32 at all if the modem has analog audio
  pins (see stage 2). The STM32 only sets volume and options with AT commands.
  So for calls, "integrating the speaker and microphone" mostly means wiring
  them to the modem correctly.
- **Path B** is needed because the STM32F411 has no DAC (no analog output). It
  sends digital audio over I2S to a small external chip:
  - MAX98357A: I2S in, speaker out (about 3 W). The simplest choice for a
    loudspeaker.
  - PCM5102A: I2S DAC with a line/headphone output (good for music in stage 4).
  - PWM + RC filter: works for simple beeps without extra chips, but the quality
    is poor.

A phone usually has one earpiece (for calls, close to the ear) and one
loudspeaker (ringtone, music, hands-free). Using two separate speakers, one per
path, is the simplest solution. Sharing one speaker needs an analog switch or a
mixer.


## 2. What to buy

- An electret microphone capsule (with a bias resistor and capacitor, as the
  modem hardware design guide shows) or a small microphone module.
- An earpiece or a small speaker (8 or 32 Ohm). Check in the modem guide what it
  can drive directly. If the output is too weak, add a small amplifier (for
  example PAM8302).
- For path B: a MAX98357A module and a small 4 - 8 Ohm speaker.


## 3. Integration steps

1. Wire the microphone and speaker to the modem, make a call from the PC
   terminal (stage 2), check that both directions work.
2. Find the modem commands for speaker volume, microphone gain and echo
   cancellation in the AT manual. Add them to the modem init and to the
   settings.
3. Connect the MAX98357A to I2S3 (PB3 CK, PA15 WS, PB5 SD).
4. Play a generated test tone (a sine wave computed in code) through I2S + DMA.
5. Play the ringtone on an incoming call (stage 2 event "incoming call"), and
   short beeps on key presses.


## 4. How serious projects do it

### 4.1 DMA double buffering ("ping-pong")

Audio is a continuous stream: at 16 kHz, a new sample is needed every 62.5
microseconds. The CPU cannot feed them one by one. Instead:

```
audio buffer: [ half A | half B ]   DMA plays it in a circle, forever

DMA finished half A  --> interrupt --> audio task fills half A with new samples
                                      (while DMA plays half B)
DMA finished half B  --> interrupt --> audio task fills half B
                                      (while DMA plays half A)
```

The audio task has one half-buffer time to prepare the next data (for example
512 samples at 16 kHz = 32 ms). If it is late, you hear a click. That is why the
audio task has the highest priority, and why the DMA interrupt only notifies the
task instead of computing audio itself.

### 4.2 Clocks and sample rates

I2S needs an exact clock for the sample rate (8, 16, 22.05, 44.1 or 48 kHz).
The STM32 makes it with the PLLI2S (the one currently enabled with the wrong
"I2C" comment). With the internal HSI oscillator the rate is slightly off; for
good audio, switch the system to the 25 MHz HSE crystal on the board. Not all
sample rates can be made exactly; the reference manual has a table of the
achievable ones for each PLL setting.

### 4.3 The audio task owns the audio

Other parts of the firmware do not write into audio buffers. They send requests:
"play ringtone", "beep", "stop". In stage 4 the music player feeds audio data
through a stream buffer. The audio task mixes or switches sources (a key beep
on top of music, the ringtone stops the music).

### 4.4 No clicks and pops

- Start and stop sound with a short fade (5 - 10 ms volume ramp), not by cutting
  the signal.
- Output silence (zeros), not random memory, when nothing plays.
- Use the amplifier's shutdown pin to switch it off when idle (also saves power).

### 4.5 Noise from the radio

GSM transmits in short bursts 217 times per second. These bursts get into audio
wires and produce a typical "bzz-bzz" sound (the famous noise you could hear
from speakers near an old mobile phone). Professional designs fight it with:

- short microphone wires, twisted pairs, away from the antenna;
- small capacitors (10 - 33 pF) on audio lines close to the modem, as the
  modem hardware guide recommends;
- good power decoupling (stage 2, chapter 2);
- a solid common ground, one star point for the audio ground.

### 4.6 Echo

During a call, the sound from the speaker reaches the microphone and the other
person hears themselves. Modems have built-in echo cancellation and noise
suppression with settings in AT commands. Turn them on and tune them before
trying anything in software.
