# Face schedule

The sketch chooses a set by the current hour, then draws from a **shuffled deck**
of that set's 6 faces every **5 minutes** on the wall clock. All 6 faces appear
before the deck is reshuffled, and the same face is never shown twice in a row.

Edit the `FACES` table near the top of `src/esp32c3-tamagotchi.ino` to change
any face. Edit `faceSetForHour()` to change the period boundaries.

## MORNING — 05:00–09:59

1. `-_-`
2. `o_o`
3. `O_o`
4. `^_^`
5. `*_*`
6. `>o<`

## AFTERNOON — 10:00–14:59

1. `O_O`
2. `o_O`
3. `o.o`
4. `>_<`
5. `-_-`
6. `^_^`

## EVENING — 15:00–19:59

1. `^_^`
2. `o_o`
3. `O_o`
4. `u_u`
5. `<3`
6. `-_-`

## NIGHT — 20:00–04:59

1. `-.-`
2. `-_-`
3. `z_z`
4. `Z_Z`
5. `o_-`
6. `Z_z`

## Overrides

- The face blinks `-_-` for 200 ms at irregular intervals: roughly **5–7 s by
  day** and **8–10 s at night** (21:00–04:59), with a 20% chance of a
  double-blink. The OLED is also dimmed at night (contrast 10 instead of 30).
- Short button press draws the next face from the current period's deck.
  Rapid-click surprises restore the face that was showing before them.
- **Two quick presses** (within 700 ms of each other) show the date, e.g.
  `Tue 24`, for **2 seconds**.
- Three quick presses show `<3` for **15 seconds**, then return to the face that
  was showing before. The blink is suppressed while the heart is visible.
- Five quick presses show `stop, please` for **2 seconds**, ten show `PLEASE!`,
  fifteen show `stop....`, and twenty show `Mnghhh!` (each for 2 seconds), then
  return to the normal face. Any message cancels the heart if it was showing.
- After **2 minutes without Wi-Fi**, the top-left label becomes `OFFLINE`
  instead of the period name. It reverts as soon as Wi-Fi is back.
- Holding the BOOT button for 5 seconds toggles the blue LED on/off. While
  latched on it stays lit; short presses still draw from the deck without
  blinking the LED.
