# NexCore Drone Flight Controller

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-ESP8266-orange)
![Arduino](https://img.shields.io/badge/Arduino-IDE-00979D)
![Python](https://img.shields.io/badge/Python-3.x-3776AB)

ESP8266-based quadcopter flight controller firmware with cascaded PID control, sensor fusion, MAVLink telemetry, safety failsafes, and Python calibration utilities.

> **Ground Station GUI** available at: [github.com/MahediIslamNadim/ground-station-gui](https://github.com/MahediIslamNadim/ground-station-gui)

## Safety Warning

Always **remove all propellers** when flashing firmware, calibrating sensors, testing motors, or running serial commands (`ARM`, `CALIBRATE`, etc.) on the workbench.

## Features

- **Sensor Fusion**: MPU6050 (accelerometer/gyroscope) + optional BMP280 (barometer) via Madgwick filter
- **PID Control**: Cascaded rate + angle PID on roll/pitch, rate-only PID on yaw
- **Flight Modes**: Stabilize, Altitude Hold, RTL (Return-to-Launch)
- **MAVLink**: MAVLink v1 telemetry over serial
- **Wi-Fi AP**: Built-in web interface for configuration
- **Safety**: Arm/disarm logic, failsafe detection, geofence, low battery cutoff
- **EEPROM**: Persistent parameter storage
- **Binary Logging**: Black-box flight data recording
- **PPM Receiver**: Standard RC receiver support

## Hardware

| Component | Specification |
| :--- | :--- |
| MCU | ESP8266 (NodeMCU, Wemos D1 Mini) |
| IMU | MPU6050 |
| Barometer | BMP280 (optional) |
| ESC | 4x PWM-controlled |
| Frame | 250mm+ quadcopter |
| Receiver | PPM-compatible |

## Wiring (I2C)

| MPU6050 / BMP280 | ESP8266 |
| :--- | :--- |
| VCC | 3.3V |
| GND | GND |
| SDA | D2 (GPIO4) |
| SCL | D1 (GPIO5) |

## Build & Upload (Firmware)

1. Install **ESP8266** board support in the Arduino IDE.
2. Ensure required libraries are available: `Wire`, `EEPROM`, `ESP8266WebServer`, `ESP8266WiFi`.
3. Select board **`NodeMCU 1.0 (ESP-12E)`** with flash size **`4MB (1MB SPIFFS)`**.
4. Open `esp8266_flight_controller/esp8266_flight_controller.ino` and upload.

> Note: `esp8266_mpu6050.ino` in the root directory is retained as a standalone single-file firmware variant; active modular firmware development lives inside `esp8266_flight_controller/`.

## Python Calibration & Port Utilities

Install the Python dependencies listed in `requirements.txt` (`pyserial`, `numpy`, `matplotlib`):

```bash
pip install -r requirements.txt
```

Check available serial ports before connecting:

```bash
python test_ports.py
```

Run the interactive calibration script:

```bash
python drone_calibration.py
```

## Project Structure

```text
drone-flight-controller/
├── esp8266_flight_controller/
│   ├── esp8266_flight_controller.ino  # Main modular firmware sketch
│   ├── config.h                       # PID, RC, battery & safety configuration
│   ├── types.h                        # Shared data structures
│   ├── globals.h                      # Global state declarations
│   ├── mpu6050.cpp / .h               # IMU driver
│   ├── bmp280.cpp / .h                # Barometer driver
│   ├── madgwick.cpp / .h              # Orientation filter
│   ├── pid.cpp / .h                   # PID controller
│   ├── motors.cpp / .h                # Motor mixing & PWM output
│   ├── rc.cpp / .h                    # PPM receiver input
│   ├── flight_modes.cpp / .h          # Flight mode logic
│   ├── safety.cpp / .h                # Failsafe & safety checks
│   ├── battery.cpp / .h               # Battery voltage monitor
│   ├── mavlink_send.cpp / .h          # MAVLink telemetry output
│   ├── serial_cmd.cpp / .h            # Serial command parser
│   ├── eeprom_params.cpp / .h         # Persistent EEPROM parameter storage
│   ├── binary_log.cpp / .h            # Black-box flight logging
│   ├── led.cpp / .h                   # Status LEDs
│   ├── wifi_ap.cpp / .h               # Wi-Fi access point & web UI
│   └── i2c.cpp / .h                   # I2C bus manager
├── drone_calibration.py               # Python sensor calibration utility
├── test_ports.py                      # Serial port detection helper
├── esp8266_mpu6050.ino                # Single-file legacy firmware sketch
├── requirements.txt                   # Python dependencies
├── .gitignore                         # Repository ignore rules
└── LICENSE                            # MIT License
```

## Serial Commands

| Command | Description |
| :--- | :--- |
| `CALIBRATE` | Run IMU calibration |
| `RESET` | Reset calibration offsets |
| `STATUS` | Show current sensor offsets |
| `SET_ACCEL_OFFSET:x,y,z` | Manually set accelerometer offsets |
| `SET_GYRO_OFFSET:x,y,z` | Manually set gyroscope offsets |
| `ARM` | Arm motors *(remove propellers first)* |
| `DISARM` | Disarm motors |
| `HELP` | List available serial commands |

## Configuration

Edit `esp8266_flight_controller/config.h` to tune PID gains, RC channel ranges, battery thresholds, and safety parameters.

## License

This project is licensed under the MIT License — see the [LICENSE](LICENSE) file for details.
