# Headless C5 Mini

A pocket SignalScout with no screen. A NiceMCU ESP32-C5 Mini sweeps 5362–5945 MHz (the 5.8 GHz
FPV band) and reports the strongest signal above the noise floor on four LEDs and a buzzer.
Receive-only: the radio never transmits (no association, no probe requests, no ESP-NOW).

Status: bench-tested on USB power (2026-12-02): it boots and scans with the onboard LED heartbeat,
and the wheel ticks an active 9 mm buzzer on IO3. Not yet checked: alerts on a real 5.8 GHz
transmitter, the click/mute, the battery and the external WS2812 LEDs.

## Parts

- NiceMCU ESP32-C5 Mini (ESP32-C5HF4, 4 MB flash, no PSRAM, no battery charger)
- 3-pin mechanical mouse-wheel encoder (A, common, B)
- 2-pin mouse click switch (pins one header position apart)
- JHEMCU LED/buzzer board (pads GND, +5V, LED, BZ−; WS2812 LEDs and an active buzzer)
- 1S Li-ion cell (3.7 V nominal, 4.2 V full), e.g. reused from a vape
- TP4056 charger module **with protection** (DW01 + 8205, six pads: IN+, IN−, B+, B−, OUT+, OUT−)
- Slide switch, SS14 Schottky diode, 2 × 100 kΩ for the battery divider

## Wiring

C5 Mini header, top to bottom. Left: IO0, IO1, IO2, IO3, IO4, RST, 3v3, GND, vin.
Right: IO15, IO14 (TX), IO12 (RX), IO10, IO9, IO8, IO7, IO6, IO5.

| Part | C5 Mini pin | Notes |
|---|---|---|
| Encoder A / common / B | IO10 / IO9 / IO8 | Plugs straight onto three neighbouring pins. The firmware drives IO9 low as the common. |
| Click switch | IO7 and IO5 | Plugs over IO6. IO7 is driven low as ground; IO5 reads the switch. |
| JHEMCU +5V / GND | **3v3** / GND | Not vin: BZ− goes straight to a pin, so the board must not see 5 V. |
| Buzzer − (or JHEMCU BZ−) | IO3 | Direct, active buzzer with + on 3v3. Open drain at full drive strength; low sounds it. |
| JHEMCU LED | IO0 (optional) | Only with `CONFIG_SCOUT_HEADLESS_WS2812`. The default build uses the board's own LED (IO23). |
| Battery sense | IO4 | Midpoint of 100 kΩ + 100 kΩ between switched battery + and GND. |

Power: cell → TP4056 B+/B−. OUT+ → slide switch → SS14 diode (band towards the C5) → **vin**.
OUT− → GND. Take the battery divider from the switch output, before the diode, so nothing
drains the cell while switched off.

- Charge through the TP4056's USB port. The C5 Mini has no charger.
- The diode stops the C5's own USB-C feeding 5 V back into the cell when you plug it in to flash.
- Never wire the cell to **3v3**: a full cell is 4.2 V and the C5's limit is 3.6 V. On vin the board's
  regulator brings it down; near empty the rail sags a little and the C5 keeps running to about 3.0 V.
- Don't reuse a cell that is swollen or dented, or that reads below 2.5 V before charging.

**Testing on USB without the battery:** skip the cell, charger, switch, diode and divider, and tie
IO4 to GND. A floating IO4 can read as a low cell and give a false
red blink. With IO4 grounded the battery features stay off.

A GPIO can sink about 20–28 mA, enough for a small active buzzer on 3.3 V. If the buzzer is weak
or the board resets when it clicks, the buzzer draws too much: put an N-MOSFET (AO3400) between
the buzzer − and GND, gate on IO3, and invert `PIN_BUZZER` in `headless.c`.

IO1, IO2 and the UART pins stay free. The board's own user LED is IO23.

## Controls

| Action | Result |
|---|---|
| Turn the wheel | Alert threshold ±2 dB (6–30 dB above the noise floor, default 10), with a tick per step unless muted. |
| Click | Mute or unmute the buzzer. |
| Hold 0.8 s | Battery level for 3 s. |

Threshold and mute are saved 2 s after the last change.

## What the LED and buzzer mean

Onboard LED (default):

- **Signal above the threshold:** the LED flashes with each click, and the clicks speed up as the
  signal gets stronger, from 2 to 30 a second. When muted, the LED still flashes.
- **Wheel turned or click pressed:** the LED stays lit while the setting shows (1.5 s, or 0.75 s for mute).
- **Hold:** 1–4 blinks for the battery level (none on USB with IO4 grounded).
- **Nothing found:** one short blink every 3 s, a double blink when the battery is low.

Four external WS2812 LEDs (`CONFIG_SCOUT_HEADLESS_WS2812`): the threshold shows in blue,
mute flashes purple or white, the battery shows in green.

- **Signal above the threshold:** 1–4 LEDs, green to red, one more LED per 6 dB. The buzzer
  clicks faster as the signal gets stronger, from 2 to 30 clicks a second.
- **Nothing found:** one short blink every 3 s on the first LED (green, or purple when muted).
- **Battery low (below 3.45 V):** that blink moves to the last LED and turns red.

## Build and flash

```powershell
.\idf.ps1 <repo>\espsoup -B build-headless -DIDF_TARGET=esp32c5 -DSCOUT_DUAL=ON -DSDKCONFIG=build-headless/sdkconfig "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.esp32c5;sdkconfig.defaults.scout-c5;sdkconfig.defaults.scout-headless" build
```

Flash it over the C5 Mini's USB-C like the C5 receiver. The USB console is off, so the board
prints nothing. Host test: `tools/test_scout_headless.c`.

Limits: 5.8 GHz only (2.4 GHz is the S3's band in the dual build), and it shows only the
strongest signal, not its channel.
