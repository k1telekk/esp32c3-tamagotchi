# Final version — saved 2026-12-03 21:39 local time

Snapshot of the current source and a matching build. **This build has not been
flashed yet** — the board was not connected when it was made; the previously
flashed firmware still had the short-lived mood bar. Flash it with the command
in "Restoring" when the board is available.

The source files here match the binaries in `firmware/` exactly (SHA-256
verified; built for `env:esp32c3`).

## Contents

- `esp32c3-tamagotchi.ino` — sketch source (copy back into `src/` to rebuild)
- `platformio.ini` — build config, ASCII build-dir workaround, and OTA target
- `FACES.md`, `README.md` — documentation as of this version
- `firmware/firmware.bin` — application image (flash at `0x10000`)
- `firmware/bootloader.bin`, `firmware/partitions.bin` — matching support images

## Face schedule

Each period is a pool of 6 faces. The firmware draws from a shuffled deck of
that pool: all 6 faces appear before it reshuffles, with no immediate repeat
(even across a reshuffle). Changing period starts a fresh deck.

| Period | Hours | Faces |
|---|---|---|
| MORNING | 05:00–09:59 | `-_-`, `o_o`, `O_o`, `^_^`, `*_*`, `>o<` |
| AFTERNOON | 10:00–14:59 | `O_O`, `o_O`, `o.o`, `>_<`, `-_-`, `^_^` |
| EVENING | 15:00–19:59 | `^_^`, `o_o`, `O_o`, `u_u`, `<3`, `-_-` |
| NIGHT | 20:00–04:59 | `-.-`, `-_-`, `z_z`, `Z_Z`, `o_-`, `Z_z` |

## Behavior

- A new face is drawn at each **5-minute wall-clock slot** (:00, :05, :10, …).
  The interval is the `FACE_SLOT_MIN` constant near the top of the sketch.
- The face blinks `-_-` for 200 ms at irregular intervals — roughly **5–7 s by
  day**, **8–10 s at night**, with a 20% chance of a double-blink.
- **Night mode, 21:00–04:59:** OLED contrast drops from 30 to 10. This starts
  one hour after the NIGHT face set, so 20:00–20:59 uses night faces at full
  brightness.
- Top-left: period label, replaced by `OFFLINE` after 2 minutes without Wi-Fi.
  Bottom-left: small NTP clock. Center: 16 px face.
- Timezone applied with `configTzTime()`; default `Europe/Warsaw`
  (`CET-1CEST,M3.5.0,M10.5.0/3`). Portal field can override it.
- Build size: **89.4% flash** (1,172,195 / 1,310,720 bytes), **13.3% RAM**.

### Button

| Action | Result |
|---|---|
| Short press | Next face from the current period's shuffled deck |
| 2 rapid clicks (within 700 ms each) | Date (`Tue 24`) for 2 seconds |
| 3 rapid clicks | `<3` for 15 seconds |
| 5 rapid clicks | `stop, please` for 2 seconds |
| 10 rapid clicks | `PLEASE!` for 2 seconds |
| 15 rapid clicks | `stop....` for 2 seconds |
| 20 rapid clicks | `Mnghhh!` for 2 seconds, then the sequence restarts |
| Hold 5 seconds | Toggle blue LED latched on/off |
| Hold 3 seconds at power-on | Open the WiFiManager portal |

Rapid-click surprises restore the face and rewind the deck, so the cards drawn
during a burst are not lost. All clicks in a burst must be within 700 ms.

## Bug fixes / optimizations

- All absolute `millis()` deadlines use signed-difference comparisons, so
  timers (blink, heart, date, messages, LED) keep working across the ~49-day
  `millis()` rollover instead of sticking or firing immediately.
- Surprise clicks restore the shuffled-deck position as well as the face, so
  the "all 6 faces per deck" guarantee still holds after a heart/message.
- Cached the current period index and Wi-Fi status instead of recomputing them
  several times per loop.

## OTA updates

ArduinoOTA advertises the board as `petc3`, password `petc3`:

```
pio run -e esp32c3-ota -t upload
```

Replace `upload_port` in `platformio.ini` with the board's IP if `petc3.local`
doesn't resolve. After an OTA update the board boots from the OTA slot; a later
USB flash writes the other slot, so erase the OTA data partition (or re-flash
via OTA) if you want the USB build to take over again.

## Restoring

Rebuild from source:

```
pio run -e esp32c3 -t upload --upload-port COM14
```

or flash the saved app image directly (bootloader/partitions are normally
already on the board):

```
esptool.py --chip esp32c3 -p COM14 write_flash 0x10000 firmware/firmware.bin
```
