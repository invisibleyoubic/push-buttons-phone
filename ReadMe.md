# It's the repository for my project of Cell Phone with push buttons
I'm going to implement fully working phone with custom OS, simple UI, keypad control, calls, SMS, files and music
I'm not planning to implement the Internet connection now

## Main Idea

* SPI display - main display with UI
* I2C display - log display
* Controlling over UART, controlling with keypad
* 2G/3G/VoLTE module for Calls and SMS
* Heart Beat LED
* SD-card module and FAT-fs
* External audio and microphone

## Kernel

* FreeRTOS as a kernel
* CMSIS and LL for STM32
* u8g2 for UI
* nanoprintf for logs (not sure yet)

## Components

* 1 STM32 Black Pill board
* 1 SPI display
* 1 I2C display
* 1 UART adapter for controls
* 1 UART 2G/3G/VoLTE module (needed)
* 1 SPI SD-card module (needed)
* 1 LED on board


I'll complete architecture overview and roadmap of development later

Now you can find my architecture and stages of development in the `documentation` folder. It's only in Russian now - I'll translate it to English later