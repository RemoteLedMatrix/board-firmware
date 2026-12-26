# RemoteLedMatrix Board Firmware

Firmware of RemoteLedMatrix, a service for programming small LED displays remotely. It runs on an ESP32 with MAX7219 LED matrices: downloads a **pattern**, a small Lua function which decides whether a pixel is lit, and calls it for every pixel of every frame.

---

## Table of Contents

- [Overview](#overview)
- [Features](#features)
- [Connections](#connections)
- [Tech Stack](#tech-stack)
- [Project Structure](#project-structure)
- [Getting Started](#getting-started)
- [How It Works](#how-it-works)
- [Design Decisions](#design-decisions)

---

## Overview

The firmware is installed once, and after that the content of the display is changed over the internet. It is responsible for:

- keeping the connection to Wi-Fi and the MQTT broker;
- getting the current pattern and replacing it when it is changed;
- running the pattern safely and drawing it on the matrices.

The firmware does not register the board and has no settings of its own: they are saved to the board by the setup script.

---

## Features

### Patterns

- Runs patterns in Lua 5.4 and passes them the time and the size of the display.
- A new pattern replaces the old one within seconds, without a restart.
- A broken pattern turns off the display, but never stops the board.
- A slow pattern just has fewer frames and does not affect the network.

### Connection

- The current pattern keeps running without a connection.
- After a failure, the board reconnects by itself with a growing pause, from 1 to 60 seconds.
- A board which was offline gets the latest pattern after it reconnects or restarts.
- If the board is deleted from the account, it erases its settings and waits for a new setup.

### Display

- Any number of matrices, in one or several rows.
- Any rotation of matrices and order of the chain, adjustable brightness and pins.

---

## Connections

| Service | Direction | Purpose |
|---|---|---|
| **API** (`backend`) | Board →, HTTPS | Requests a download link of the pattern |
| **S3** | Board →, HTTPS | Downloads the source code of the pattern |
| **AWS IoT Core** | → Board, MQTT over TLS | Notifies about a new pattern or the deletion of the board |
| **Setup script** (`setup-script`) | → Board, USB | Installs the firmware and saves the settings |
| **NTP server** (`pool.ntp.org`) | Board →, UDP | Current time |

In AWS IoT Core, the credentials of the board are checked by `authorizer`. The functions and limits of the Lua sandbox must be the same as in `backend` and `frontend`.

---

## Tech Stack

| Technology | Role |
|---|---|
| **C++** | Language |
| **ESP-IDF 5.5** | Framework: Wi-Fi, HTTP, MQTT, TLS, storage, SPI |
| **FreeRTOS** | Runs the network and rendering on different cores |
| **Lua 5.4** | Runs patterns, included in `components/lua` |
| **GitHub Actions** | Tests, builds and releases |

---

## Project Structure

```
board-firmware/
├── main/
│   ├── main.cpp                    # Startup, connections and pattern updates
│   ├── wifi.cpp mqtt.cpp api.cpp   # Network
│   ├── clock.cpp                   # Unix time from NTP
│   ├── pattern.cpp                 # Lua sandbox
│   ├── renderer.cpp                # Task which draws frames
│   ├── display.cpp layout.cpp      # MAX7219 driver, arrangement of matrices
│   └── settings.cpp                # Settings stored on the board
├── components/lua/                 # Lua sources
├── test/                           # Tests which run on a computer
├── partitions.csv                  # Flash memory layout
└── sdkconfig.defaults              # ESP-IDF settings
```

---

## Getting Started

### Requirements

- An ordinary ESP32 (not S2, S3 or C3) with at least 4 MB of flash memory
- MAX7219 matrices
- Docker, or a local installation of [ESP-IDF 5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5.7/esp32/get-started/), to build the firmware

### Installation

To use a board, building is not needed: the setup script downloads the ready-made firmware, installs it and saves all settings.

### Build

```bash
docker run --rm -v "${PWD}:/project" -w /project espressif/idf:v5.5.7 bash -c "idf.py build && idf.py merge-bin -o firmware.bin"
```

The result is `build/firmware.bin`, which the setup script accepts with `--firmware`. The board writes its log to USB at 115200 baud.

### Tests

```bash
docker run --rm -v "${PWD}:/project" -w /project espressif/idf:v5.5.7 bash -c "cmake -S test -B /tmp/test && cmake --build /tmp/test && /tmp/test/tests"
```

They check the Lua sandbox and the arrangement of matrices, and do not need a board.

---

## How It Works

### Pattern Sandbox

Every pattern runs in its own clean Lua environment, which only offers pure functions. A pattern can use 48 KB of memory and 10,000 Lua instructions per call.

The pattern is called as `f(x, y, context)`. The context is the same for all pixels of a frame:

| Field | Value |
|---|---|
| `elapsed_millis` | Milliseconds since the pattern started |
| `unix_millis` | Unix time in milliseconds, 0 until the time is known |
| `display_width` | Width of the display in pixels |
| `display_height` | Height of the display in pixels |

### Rendering

A separate task on the second core calculates frames and sends them to the matrices over SPI. Coordinates of pixels are converted to positions in the chain, taking into account the rotation and order of matrices. A new pattern interrupts the current one and starts from zero time.

### Updates

The main task requests the pattern when the board connects to Wi-Fi, subscribes to MQTT or receives an event. If the code has not changed, the animation continues without a restart.

### Clock

After the first connection to Wi-Fi, the board starts synchronizing its clock over NTP. Only patterns use this time, nothing else depends on it.

### Settings

All settings are in the separate `nvs` partition of the flash memory: credentials of the board, Wi-Fi, server addresses and the arrangement of matrices. The board erases them only if it is deleted or the API rejects its credentials.

---

## Design Decisions

- **Settings are separate from the firmware.** All boards use the same file, and an update does not affect their settings. The address and size of the partition and the names of the keys are a contract with the setup script.
- **Patterns are checked again on the board.** The server checks them in advance, but only the board knows the real size and time, so a pattern can still fail. This must not affect the rest of the firmware.
- **The memory limit is chosen for ESP32.** Wi-Fi and TLS need most of the free memory, and 48 KB is what is left for a pattern. The server and the browser use the same value, so a pattern does not fail only on the board.
- **Rendering has its own core.** The network works on the other one, so even the slowest pattern does not break the connection or block an update.
- **Events contain no code.** The board gets the pattern in the same way after an event, a reconnection or a restart.
- **Settings are erased only after a clear answer.** An unavailable server or a rejected MQTT connection is not a reason: the board asks the API and checks that it was the credentials that were rejected.
- **Server certificates are verified.** The firmware uses the root certificates included in ESP-IDF, so boards need no certificates of their own.
