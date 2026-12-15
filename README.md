# Smart_Pill_Dispenser
IoT smart pill dispenser using NodeMCU (ESP8266) and Arduino Uno with web-triggered reminders, IR slot sensing, LCD display, and dose confirmation.
# IoT Smart Pill Container & Medicine Reminder

A dual-controller smart medicine reminder prototype built with a **NodeMCU (ESP8266)** and an **Arduino Uno** to help elderly users track medication schedules and confirm whether a dose is taken **before** or **after** food.

## System Architecture

- **NodeMCU (ESP8266):** Hosts the web configuration interface and sends dispensing commands (`DISPENSE:<slot>:<pill>:<BEFORE_FOOD|AFTER_FOOD>`) over UART.
- **Arduino Uno:** Drives the 16x2 I2C LCD, slot LEDs, buzzer, confirmation push button, and HW-201 IR slot sensors, and sends status updates (`STATUS:ALARM_STARTED`, `STATUS:DOSE_CONFIRMED`) back to the NodeMCU.
- **Logic Level Safety:** Uses `SoftwareSerial` on Arduino Uno **Pin 10 (RX)** and **Pin 11 (TX)** (connected to NodeMCU **D6** and **D5**), with a **1kΩ / 2.2kΩ voltage divider** stepping the Uno's 5V TX signal down to 3.3V for NodeMCU RX and a common `GND` across both boards.

## Pinout Summary

| Component | Pin / Connection | Notes |
| :--- | :--- | :--- |
| NodeMCU TX -> Uno RX | NodeMCU `D6` -> Uno `Pin 10` | `SoftwareSerial` at 9600 baud |
| Uno TX -> NodeMCU RX | Uno `Pin 11` -> `1kΩ / 2.2kΩ` divider -> NodeMCU `D5` | 5V to 3.3V step-down |
| Common Ground | Shared `GND` | NodeMCU, Uno, and peripherals |
| 16x2 I2C LCD | `SDA` -> `A4`, `SCL` -> `A5`, `VCC` -> `5V` | Address typically `0x27` or `0x3F` |
| Slot LEDs (1–3) | Pins `2`, `3`, `4` | Active slot indicator |
| Confirmation Button | Pin `7` | Backup manual dose confirmation |
| Buzzer | Pin `8` | Audible reminder and alert tone |
| IR Slot Sensors (1–3) | `A0`, `A1`, `A2` | Slot-open detection |

## Demo & Expo Note

Our working hardware prototype was demonstrated and recorded prior to the expo. During transport and venue setup, ambient expo lighting affected IR sensor readings and a broken breadboard rail disrupted live re-assembly, so we presented our recorded working demo alongside the hardware architecture and code.
