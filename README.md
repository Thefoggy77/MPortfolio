# Thefoggy | Electronics Portfolio

Student portfolio of Mansouri Mohamed Amine: Embedded systems engineering Master's student:
       Electronic Engineering (Bachelor's degree, 2023-2026) at USTHB, Algiers.


I design connected devices end to end: schematic and PCB, firmware, then a 3D-printed enclosure.


## Projects

### 01 - Smart WiFi Clock (final-year project)
ESP32-C3 SuperMini driving a 32x8 MAX7219 LED matrix.
- Time over NTP, weather from the OpenWeatherMap API, Pomodoro timer
- Browser-based settings and over-the-air (OTA) firmware updates
- Enclosure modelled in Fusion 360 over 4 iterations, printed in black PETG

### 02 - Custom Macroboard
Hot-swap macro pad built on the Raspberry Pi RP2040.
- 3x3 keys, 3 rotary encoders, 9 RGB LEDs, USB-C
- Custom PCB, QMK firmware remappable live with VIA
- Multi-part case designed in Fusion 360

### 03 - ESP32-S3 Dev Board
Development board designed in KiCad.
- ESP32-S3-MINI-1-N8, USB-C with ESD protection, 3.3 V LDO
- BME280 temperature/humidity sensor, RGB LED, SPI and programming headers
- Schematic, PCB layout and BOM included

### 04 - Texas Instruments MSPM0 Board
Development board built around the TI MSPM0G3507, designed in KiCad.
- USB-C input with USBLC6-2 ESD protection and an SPX3819 3.3 V LDO
- CH340E USB-to-UART bridge, 8 MHz crystal, Tag-Connect TC2030 footprint for SWD programming
- LIS2DH accelerometer on I2C with two interrupt lines
- 2-layer board, 53 x 25.25 mm, with BOM, placement file and Gerbers prepared for JLCPCB assembly
- Schematic, KiCad source, interactive BOM and STEP model included

### 05 - [Desky](https://github.com/Thefoggy77/Desky) · Smart Clock AI Assistant
ESP32-C3 firmware based on zclaw that chats through Telegram and sends messages to an ESPTimeCast clock.
- Supports OpenRouter, OpenAI and Anthropic; clock messages are limited to 120 characters
- Adds clock controls for timers and alarms
- Includes a prebuilt firmware image and setup script for Wi-Fi, AI provider and Telegram settings

## Tools
KiCad, EasyEDA, Autodesk Fusion 3D, LTSpice, Arduino IDE, QMK/VIA, Wokwi, CCStudio. 

## Contact
- Student email: mohamedamine-mansouri@etu.usthb.dz
- Email: mohamed2810.dz@gmail.com

## Website build and deployment
Keep `index.html` as the unchanged source page. Run `python scripts/build_site.py` to generate `dist/`: the build moves its inline CSS and scripts into `assets/`, and loads the existing interactive BOM files from `projects/` while preserving their `srcdoc` iframe context. Run `python -m unittest discover -s tests -v` to validate the generated page.

The GitHub Actions workflow deploys `dist/` to GitHub Pages when changes are pushed to `main`. Set the repository's Pages source to **GitHub Actions** in Settings > Pages.

© Mansouri Mohamed Amine. All rights reserved.
