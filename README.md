# ESP32-C3 Tamagotchi + clock

Small Tamagotchi-style pet with an NTP-synced clock for the AliExpress
**ESP32-C3 supermini with 0.42" OLED** board.

## What it does

- Display shows one centered face, with small text in the corners: the current
  period (`MORNING` / `AFTERNOON` / `EVENING` / `NIGHT`) top-left, the NTP clock
  (`HH:MM`) bottom-left.
- 24 text faces: **6 per part of the day** — morning (05–09), afternoon
  (10–14), evening (15–19), night (20–04). Faces come from a **shuffled deck**:
  all 6 appear before it reshuffles, with a new face every **5 minutes on the
  wall clock** and no immediate repeats. It blinks `-_-` at irregular intervals
  (roughly 5–7 s by day, 8–10 s at night) with an occasional double-blink.
  Edit the `FACES` table near the top of the sketch to change any face or time
  boundary. See [FACES.md](FACES.md) for the full schedule.
- From **21:00–04:59** the display dims and blinks more slowly.
- Short press draws the next face from the deck; **two quick presses show the
  date** (`Tue 24`) for 2 seconds; three show `<3` for 15 seconds. Five, ten,
  fifteen and twenty quick presses show `stop, please`, `PLEASE!`, `stop....`
  and `Mnghhh!` for 2 seconds each, then return to the previous face. Holding
  the BOOT button for 5 seconds toggles the blue LED on/off (stays lit when
  latched on).
- Wi-Fi/NTP runs in the background to drive the face set and clock. After
  2 minutes without Wi-Fi, the top-left label reads `OFFLINE`.
- Wi-Fi credentials are configured through a **WiFiManager** captive portal —
  no hardcoded SSID/password.
- Timezone is also a portal field, defaulting to `Europe/Warsaw`
  (`CET-1CEST,M3.5.0,M10.5.0/3`, automatic DST). Change it to any POSIX TZ
  string without recompiling.

## Pins

| Function | GPIO |
|---|---|
| OLED SDA | 5 |
| OLED SCL | 6 |
| Button | 9 (active LOW — the BOOT button) |
| Blue LED | 8 (active **LOW**) |

## Setup

### Arduino IDE

1. Install libraries: **U8g2** (olikraus) and **WiFiManager** (tzapu).
2. Install the **esp32** board package and select:
   - Board: `ESP32C3 Dev Module`
   - USB CDC On Boot: `Enabled`
   - Flash Size: `4MB`
3. Open `esp32c3-tamagotchi.ino` and upload.

### PlatformIO

Requires [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/)
(`pio`) or the VS Code extension. The libraries (U8g2, WiFiManager) are pulled
automatically from `lib_deps` in [platformio.ini](platformio.ini) on the first
build — nothing to install by hand.

**Build only** (no board attached):

```powershell
pio run -e esp32c3
```

The images land in the `build_dir` configured in `platformio.ini`:

| File | Purpose | Flash offset |
|---|---|---|
| `firmware.bin` | application image | `0x10000` |
| `bootloader.bin` | bootloader | `0x00000` |
| `partitions.bin` | partition table | `0x08000` |

A prebuilt copy of the current release is also checked in under
[`final/firmware/`](final/firmware).

**Flash over USB** (PlatformIO auto-detects the port):

```powershell
pio run -e esp32c3 -t upload
```

Name the port explicitly if detection fails — on Windows it looks like `COM5`
(check Device Manager):

```powershell
pio run -e esp32c3 -t upload --upload-port COM5
pio device monitor --port COM5 --baud 115200
```

**Clean rebuild** after changing `platformio.ini` or the board package:

```powershell
pio run -e esp32c3 -t clean
pio run -e esp32c3
```

> **Build directory:** `platformio.ini` keeps artifacts in the system temp
> folder (`${sysenv.TEMP}/pio-build-tamagotchi`) instead of `.pio/` — a
> workaround for a Windows GNU `ld` bug when the project path contains
> non-ASCII characters. Override it any time with the `PLATFORMIO_BUILD_DIR`
> environment variable. On macOS/Linux (where `TEMP` may be unset), set
> `build_dir = /tmp/pio-build-tamagotchi` in `platformio.ini` or export
> `PLATFORMIO_BUILD_DIR=/tmp/pio-build-tamagotchi`.

## First boot

1. The board creates an access point named **`PetC3`**.
2. Connect to it with your phone/laptop; the portal opens at `192.168.4.1`.
3. Select your Wi-Fi network, enter the password, and optionally edit the
   timezone field.
4. The board reboots, connects, and shows the synced time.

Hold the button for **3 seconds while powering on** to reopen the portal.

## Notes

- Wi-Fi/NTP provides **UTC only**, so the POSIX timezone rule is applied with
  `configTzTime()` (which sets TZ after starting SNTP).
- If the display appears upside down, change `U8G2_R0` to `U8G2_R2` near the
  top of the sketch.
- Current build: 85% flash (1,117,075 bytes), 12% RAM (39,552 bytes).
- No OTA — this is a one-shot firmware. To update, reflash over USB.
