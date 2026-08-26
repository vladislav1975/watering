## ✨ Features

### 💧 Automatic watering
- Continuously monitors soil moisture.
- Starts the pump when moisture falls below the selected target.
- Adjustable automatic watering duration.
- Automatic cooldown period after watering.

### 🌱 Soil moisture monitoring
- Capacitive soil moisture sensor.
- Analog sensor reading.
- Software filtering to reduce measurement noise.
- Adjustable dry/wet calibration.

### 💦 Manual watering
- Manual watering mode from the encoder menu.
- Adjustable manual watering duration.
- Manual watering works independently of the automatic moisture threshold.

### 🖥 LCD user interface
16×2 I2C LCD with:

- Informative main screen.
- Animated startup screen.
- Custom LCD characters.
- Water drop animations.
- Gear animations.
- Watering animation.
- Cooldown / soaking animation.
- Manual watering animation.
- System information screen.

### ⚙️ Settings menu

The user can configure:

- Target soil moisture.
- Automatic pump time.
- Manual watering time.
- Sensor calibration.
- LCD backlight timeout.
- Manual watering.

Settings are stored in EEPROM and remain after power loss.

### 🛡 Reliability features

- AVR Watchdog Timer.
- Non-blocking UI during normal operation.
- Pump controlled by a dedicated state machine.
- Sensor protection logic.
- Pump is blocked when the moisture sensor is detected as faulty.
- Automatic recovery when the sensor becomes available again.

---

# 🔧 Hardware

## Main components

| Component | Description |
|---|---|
| Arduino Nano | ATmega328P |
| Soil sensor | Capacitive Soil Moisture Sensor v1.1 |
| Pump | 5 V submersible water pump |
| MOSFET driver | IRF520 module |
| Display | 16×2 I2C LCD |
| Encoder | Rotary encoder with push button |
| Power supply | 5 V DC power supply |

---

# 🔌 Pin Configuration

| Arduino Nano pin | Function |
|---|---|
| A0 | Soil moisture sensor |
| D3 | Pump control |
| D7 | Encoder CLK |
| D8 | Encoder DT |
| D9 | Encoder push button |
| A4 | I2C SDA |
| A5 | I2C SCL |

All components share a common **GND**.

---

# 🖥 User Interface

## Startup

When the system starts, an animated introduction is displayed.

The startup sequence includes:

- Water drop animation
- System name
- Firmware loading animation
- Firmware version
- Author information
- System ready message

The intro speed, firmware version and author can be easily changed in the source code.

Example:

```cpp
#define INTRO_SPEED 70
#define FW_VERSION  "TEST 26.0"
#define AUTHOR      "Vlad"
````

### Intro speed

Smaller value = faster animation.

```cpp
#define INTRO_SPEED 50
```

Larger value = slower animation.

```cpp
#define INTRO_SPEED 100
```

---

# 🌿 Main Screen

The main screen provides information about the current system state.

Example:

```text
M:63% T:55%
SOIL ████████ 🌱
```

The display can also show:

* Current moisture
* Target moisture
* Pump status
* System status

During watering, a dedicated animated watering screen is displayed.

---

# 💧 Watering

When the measured soil moisture falls below the target:

```text
Moisture < Target
       ↓
Pump ON
       ↓
Watering timer
       ↓
Pump OFF
       ↓
Cooldown / Soaking
       ↓
Normal monitoring
```

The watering process is controlled by a state machine.

This prevents the main program from being unnecessarily blocked during normal operation.

---

# ⏳ Cooldown / Soaking

After watering, the system waits before allowing another automatic watering cycle.

This gives the water time to spread through the soil and allows the moisture sensor to respond.

During this period the LCD displays an animated cooldown / soaking screen.

---

# 💦 Manual Watering

Manual watering can be started from the settings menu.

The user can configure the manual watering duration and start the pump manually.

Manual watering does not depend on the current soil moisture value.

---

# 🎛 Encoder Control

The rotary encoder is used for:

* Navigating the menu.
* Changing values.
* Entering settings.
* Starting manual watering.
* Confirming changes.

The LCD automatically wakes when the user interacts with the encoder.

After a period of inactivity, the LCD backlight can automatically turn off.

---

# 💡 LCD Backlight

The backlight timeout is configurable.

Possible behavior:

* Backlight automatically turns off after inactivity.
* Any encoder interaction wakes the display.
* Timeout can be changed from the menu.
* `0` can be used for permanently enabled backlight.

---

# 🧪 Sensor Calibration

The system provides dry/wet calibration.

The user can calibrate:

1. Dry sensor value.
2. Wet sensor value.

These values are stored in EEPROM.

The raw ADC reading is converted into a moisture percentage:

```text
Dry sensor  → 0%
Wet sensor  → 100%
```

---

# 🛡 Sensor Protection

The watering system includes protection against abnormal moisture sensor readings.

If the sensor is detected as unavailable or invalid:

```text
Sensor error
     ↓
Pump blocked
     ↓
System waits
     ↓
Sensor becomes valid
     ↓
Normal operation resumes
```

This prevents the pump from continuously running because of a sensor failure.

---

# 💾 EEPROM

User settings are stored in the Arduino Nano EEPROM.

Stored parameters include:

* Target moisture.
* Automatic pump time.
* Manual watering time.
* Dry calibration value.
* Wet calibration value.
* LCD backlight timeout.

Settings survive a power cycle.

---

# 🛠 Software

## Platform

* Arduino Nano
* ATmega328P
* Arduino framework

## Libraries

The project uses:

```cpp
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <EEPROM.h>
#include <SimpleRotary.h>
#include <avr/wdt.h>
```

### Libraries

* **Wire** — I2C communication.
* **LiquidCrystal_I2C** — LCD control.
* **EEPROM** — persistent settings storage.
* **SimpleRotary** — rotary encoder handling.
* **avr/wdt** — watchdog timer.

---

# 🧠 Software Architecture

The program is based on several simple state machines.

### User interface

```text
MAIN_SCREEN
     ↓
MENU
     ↓
EDIT_VALUE
     ↓
MANUAL_PROGRESS
     ↓
MAIN_SCREEN
```

### Automatic watering

```text
IDLE
 ↓
WATERING
 ↓
COOLDOWN
 ↓
IDLE
```

The UI animations and timers use `millis()` during normal operation instead of long blocking delays.

The only intentional blocking delays are used during the one-time startup intro.

---

# ⚡ Power

The system uses a 5 V DC power source.

The pump and Arduino share a common ground.

The pump is switched through an IRF520 MOSFET module.

> ⚠️ Make sure the selected 5 V power supply can provide enough current for both the Arduino and the pump.

For mains-powered installations, use an enclosed, properly rated AC/DC power supply and follow appropriate electrical safety practices.

---

# 📁 Project Versions

### TEST 25.2

The stable functional base version of the project.

### TEST 26.0

UI upgrade based on TEST 25.2.

Main improvements:

* Animated intro.
* Custom LCD characters.
* Improved main screen.
* Improved settings menu.
* Watering animations.
* Cooldown animation.
* Manual watering animation.
* Backlight timeout setting.
* Manual watering mode.
* Manual watering duration.
* System information.

---

# 🚀 Future Development

The current hardware and software functionality is considered complete.

Future development may focus on:

* Hardware improvements.
* Long-term reliability testing.
* Enclosure design.
* PCB design.
* Power supply improvements.
* Further UI polishing.

No additional functionality is required for the current hardware configuration.

---

# 👨‍💻 Author

**Vlad**

Automatic Plant Watering Station
Firmware: **TEST 26.0**

---

# 📜 License

This project is provided for personal, educational and experimental use.

Feel free to study, modify and improve the project.

---

## 🌱 Final Goal

The goal of this project is simple:

> **Keep the plant watered automatically — and do it with a little style. 💧🌱**
