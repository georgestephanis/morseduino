# Arduino Nesso N1 Reference

Source reviewed: https://docs.m5stack.com/en/core/Arduino_Nesso_N1

## Quick Summary

Arduino Nesso N1 is a compact ESP32-C6 based IoT device co-developed by Arduino and M5Stack, aimed at monitoring and automation use cases. It combines modern wireless protocols, a small touch display, onboard sensors, battery power, and expansion connectors.

## Core Hardware

- SoC: ESP32-C6
- CPU: RISC-V single-core 160 MHz (high-performance) + RISC-V low-power core 20 MHz
- Flash: 16 MB
- Wireless:
- 2.4 GHz Wi-Fi 6
- Thread
- Zigbee
- Matter-capable platform support
- LoRa:
- SX1262 transceiver
- 850-960 MHz operating range (regional configuration dependent)

## Display and UI Hardware

- Display controller: ST7789
- Panel: 1.14 inch IPS LCD
- Resolution: 135 x 240
- Touch controller: FT6336
- Other onboard UI/feedback parts:
- Programmable button
- Status indicator LED
- Buzzer
- IR transmitter

## Sensors and Power

- IMU: BMI270 (6-axis)
- Battery: 3.7 V, 250 mAh Li-ion (integrated)
- Input power: 5 V
- Operating temperature: 0 to 40 C

## Expansion and Connectors

- Qwiic interface available
- HY2.0-4P Grove-style port listed as PORT.A:
- GND
- 5V
- G5
- G4
- 2.54-8P Hat-compatible bus (M5Stack expansion ecosystem)
- USB data lines exposed for programming/debug

## Pin/Subsystem Notes From PinMap Section

The docs identify subsystem connectivity groups rather than only user GPIO labels:

- LCD on SPI lines (MOSI, SCK, CS, RS)
- Touch FT6336 (I2C, addr 0x38)
- IMU BMI270 (I2C, addr 0x68)
- LoRa SX1262 on SPI plus BUSY/IRQ
- PI4IOE5V6408 I/O expanders at I2C addresses 0x43 and 0x44
- Power/LCD/Grove enable lines are controlled through expander-managed signals

Important practical takeaway: enabling/disabling power domains (for example Grove power, LCD backlight, etc.) may involve expander or board-support library calls, not only raw pinMode/digitalWrite on direct GPIO.

## Device Button Behavior (from docs)

- Single click: power on or reset
- Double click: power off
- Long press: enter program download mode

Download mode note from docs:

- Hold reset while connected over USB
- Blue LED flashing indicates download mode

## Development References

- Arduino IDE programming tutorial:
- https://docs.m5stack.com/en/arduino/arduino_nesso_n1/program
- Arduino official user manual:
- https://docs.arduino.cc/tutorials/nesso-n1/user-manual/
- Full pinout PDF:
- https://docs.arduino.cc/resources/pinouts/TPX00227-full-pinout.pdf
- Datasheet links page includes:
- Nesso N1 datasheet PDF
- SX1262 datasheet
- ESP32-C6 datasheet

## Implications For This Morse Project

- Current sketch can read paddles via plain GPIO inputs if wired to available pins.
- If using the onboard HY2.0-4P Grove-style PORT.A specifically, signals are documented as G5 and G4.
- Display output is not automatic: the LCD is ST7789-based, so showing decoded text requires an explicit graphics/display library setup and draw calls.
- Touch input and some board control signals likely rely on board support abstractions or explicit bus setup.

## Known Arduino IDE Pitfalls

- `LED_BUILTIN` resolves to `ExpanderPinError` on this board — the onboard LED is behind the PI4IOE5V6408 I/O expander and cannot be used with `pinMode`/`digitalWrite`. Do not assign it to a `uint8_t` pin variable.
- `A0` (and other Arduino analog aliases) are **not declared** in the ESP32-C6 Nesso N1 variant. Use `esp_random()` for entropy instead of `analogRead(A0)`.
- Grove/LCD power domain control likely requires expander writes or M5Unified calls, not direct GPIO.

## Caveats

- The web page is a product/docs overview, not a complete electrical timing/driver guide.
- For production-level pin certainty and initialization sequences, use:
- Full pinout PDF
- Official user manual
- Arduino core/board support package examples for Nesso N1
