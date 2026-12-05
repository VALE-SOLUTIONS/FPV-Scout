# SignalScout

**A pocket, receive-only drone signal scanner for the ESP32-C5.** SignalScout listens on 2.4 and 5.8 GHz and tells you, on screen and out loud, when analog FPV video, digital video (DJI / Walksnail), control links (ExpressLRS, DJI) or Remote ID broadcasts are nearby. It never transmits.

<p align="center">
  <img src="docs/img/scout-menu.png" width="30%" alt="Scanning main menu with four signal cards">
  <img src="docs/img/scout-waterfall.png" width="30%" alt="Video scanner with a waterfall above full-width analog video">
  <img src="docs/img/scout-spectrum.png" width="30%" alt="Spectrum page with the live sweep and waterfall">
</p>
<p align="center"><sub>Firmware-rendered previews with simulated data, from an earlier build (the menu's fourth shortcut is now <b>Alerts</b>).</sub></p>

## Pick your board

SignalScout needs an **ESP32-C5**, the only ESP32 that receives 5.8 GHz.

| Board | Screen | Touch | Voice + tones | Signal LED | Battery gauge | How to install |
|---|---|---|---|---|---|---|
| **RockBase NM-CYD-C5** | 2.8" 320×240 | ✅ | clicks only | ✅ | — | [One-click installer](#install-in-3-steps) |
| **Waveshare ESP32-C5-Touch-LCD-1.69** | 1.69" 240×280 | ✅ | ✅ speaker | — | ✅ LiPo % | [Build from source](docs/build.md#waveshare-esp32-c5-touch-lcd-169-experimental) |
| **Waveshare ESP32-C5-LCD-1.47** | 1.47" 172×320 | BOOT button | — | ✅ | — | [Build from source](docs/build.md#waveshare-esp32-c5-lcd-147-experimental) |
| **NiceMCU ESP32-C5 Mini** (no screen) | — | encoder | buzzer | ✅ | ✅ ADC | [Headless guide](docs/headless-c5mini.md) |

Not sure? Get the **NM-CYD-C5**: it has the largest screen and a ready-made installer.

## Install in 3 steps

1. **Download** [SignalScout-Offline-Flasher.html](https://github.com/VALE-SOLUTIONS/SignalScout/releases/latest/download/SignalScout-Offline-Flasher.html) from the latest release.
2. **Open** it in desktop **Chrome** or **Edge** (it works offline, straight from your Downloads folder).
3. **Plug in** the board's USB-C port, click **Connect board**, then **Install**. The installer enters download mode, checks the chip and verifies the write.

Want to try it first? The [offline simulator](https://github.com/VALE-SOLUTIONS/SignalScout/releases/download/v1.19.0/SignalScout-Offline-Simulator.html) runs in your browser with demo signals, no hardware needed ([guide](https://github.com/VALE-SOLUTIONS/SignalScout/wiki/Offline-Simulator)).

> The release installer covers the NM-CYD-C5. The Waveshare boards are built from source for now: see [Build SignalScout](docs/build.md).

## How to use it

Turn it on. The **main menu** scans everything in a loop, and each card lights in its signal colour when something is found:

| Card | Colour | Finds |
|---|---|---|
| Analog Video | 🟨 yellow | Analog FPV video on all 48 A/B/E/F/R/L channels |
| Digital Video | 🟧 orange | Wideband digital video; *Likely DJI O4* / *Likely Avatar* when the timing fits |
| Control Links | 🟩 green | ExpressLRS and DJI-style 2.4 GHz control links |
| Remote ID | 🟦 blue | Wi-Fi and Bluetooth Remote ID broadcasts |

Tap a card to open its scanner for detail; leaving it puts the menu back to scanning everything.

<p align="center"><img src="docs/img/controls.svg" width="90%" alt="Controls: tap to open, double-tap the plot for full screen, swipe left for back, swipe up or down for pages, hold 1.5 seconds to mute; BOOT press mutes, double press dismisses, hold ignores; PWR press turns the screen off, hold 3 seconds powers off"></p>

### Example: a quad flies in

1. The Analog Video card turns yellow and shows **R5 / 5843 MHz**. The screen edge flashes yellow and the Geiger clicks speed up as the signal gets stronger.
2. After a moment's check, the voice calls out **"Analog F P V. Likely."**
3. As it gets closer: **"Analog F P V. In close proximity."**, then **"Contact imminent."**
4. **Swipe left** (or tap the card) to see the video. **Tap the video** for full-screen landscape.
5. Seen enough? **Double-press BOOT** → *"Alert dismissed."* (quiet for 5 minutes). Double-press again → *"Alert reacknowledged."*
6. Just want silence but keep watching? **Single-press BOOT** (or hold the screen 1.5 s) → *"Alerts muted."* The flash and LED keep going.
7. It's your own quad? **Hold BOOT** → *"Alert ignored."* That signal won't alert again.

### What the voice says

Each callout is **type + confidence**, never a frequency:

| Type | Confidence (strongest wins) |
|---|---|
| "Analog F P V" · "Digital video" · "D J I video" · "Walksnail video" · "E-L-R-S control link" · "D J I control link" · "Remote I D drone" | "Contact imminent" › "In close proximity" › "Likely" › "Possible" |

Each type also has its own tone (digital video plays a rising chime). **Test alerts** says *"Voice alert test."*, and on a battery the 1.69 warns *"Warning. Battery low."* at 15 % (every 5 min) and *"Warning. Battery critical."* at 5 % (every minute), unless it's charging.

## Settings

Open **Alerts** from the menu or **Settings → Alerts & Sound**; **Settings** holds everything else. On small screens the list continues on a second page: tap **More**. Changing a setting never sets off an alert; use **Test alerts** to hear and see them.

**Alerts**

| Option | Choices | Tip |
|---|---|---|
| Voice | On / Off | Spoken callouts (Waveshare 1.69) |
| Voice repeat | Single / Continuous / Limited | *Single* = once per contact · *Continuous* = every 10 s · *Limited* = every N minutes |
| Repeat every | 1 / 2 / 5 / 10 / 15 min | Shown only for *Limited* |
| Callout style | Detailed / Simple | *Detailed*: "Analog F P V. Likely." · *Simple*: "Analog video signal detected." (no confidence) |
| Geiger clicks | On / Off | Click rate follows signal quality |
| Click sound | Classic / Cricket / Scritch / Warble / Ticking | Short clicks · three quick chirps · raspy chatter · rising and falling notes · short dry ticks |
| Screen flash | On / Off | Coloured edge flash, like a "hit" indicator |
| LED | On / Off | Boards with an RGB LED |
| Volume | Low / Medium / High | Speaker volume on the 1.69; click length on buzzer boards |
| Vibration | Off / Alerts / + Geiger | Boards with a vibration motor (set `CYD_C5_VIBRATION_GPIO`, e.g. IO4 on the CYD, through a MOSFET module). 1 buzz for *possible* / *likely*, 2 for *close*, 3 long ones for *imminent*; *+ Geiger* adds a short buzz per click. Keeps buzzing when muted |
| Vibration level | Low / Medium / High | Motor strength (41 / 68 / 100 % PWM); each buzz starts with a short full-power kick so the motor always spins up |
| Sensitivity | Low / Medium / High | **Low** = only *close* and *imminent* · **Medium** = from *likely* · **High** = everything, including *possible* |

**Settings** has a page per signal (Analog, with **Auto rescan**; Digital; Control; Remote ID), **Calibration** (record a known-clean reference per signal type, see the [calibration guide](https://github.com/VALE-SOLUTIONS/SignalScout/wiki/Signal-Calibration)) and **Display**:

| Display option | Choices |
|---|---|
| Orientation | Portrait / Landscape |
| Flip 180 | On / Off |
| Wallpaper | Main / All / Off (PNG or animated GIF from microSD; **Next wallpaper image** picks another) |
| Button opacity | 100 / 85 / 70 / 55 / 40 % |
| Start page | Menu, a scanner, Spectrum, Signal Log or Settings |
| Calibrate touch | Re-run touch calibration |

**Quick recipes**

- *Quiet but alert, e.g. at a field with friends:* Sensitivity **Low**, Voice repeat **Single**.
- *Watching for anything new:* Sensitivity **High**, Voice repeat **Limited**, every **2 min**.
- *Silent, visual only:* Voice **Off**, Geiger clicks **Off**, keep Screen flash **On**.

## Battery (Waveshare 1.69)

Plug a 3.7 V LiPo into the MX1.25 battery socket. The menu's top-right corner shows the charge, read from the board's fuel gauge:

```
SignalScout        [███░] 76%     green above 50 %, yellow 21-50 %, red 20 % or less, teal while charging
```

In landscape only the icon is shown. Without a battery the firmware version is shown there instead. Press **PWR** to blank the screen (alerts still sound; tap the screen to wake it during an alert), and hold it for **3 s** to power off.

## Other pages

- **Spectrum**: live trace, peak frequency and waterfall for 2.4 or 5.8 GHz. **Hold** freezes it.
- **Video scanner**: auto-sweep, manual band/channel or a frequency from 5362 to 5945 MHz, **Continue** to skip to the next signal, and RSSI / LQ readouts.
- **Signal Log**: up to 32 detections kept across restarts. Drag to scroll, tap for details, save to microSD as CSV.

## Docs

- [SignalScout Wiki](https://github.com/VALE-SOLUTIONS/SignalScout/wiki)
- [Installation, recovery, calibration and controls](docs/scanner.md)
- [Build from source](docs/build.md) · [Manual flash images and offsets](firmware/README.md) · [Offline flasher source](tools/offline-flasher)
- [Validation and remaining hardware checks](docs/validation.md) · [Composite Bench](docs/composite-bench.md)
- [Recovered code and video provenance](docs/reused-sources.md) · [Branding and compatibility](docs/branding.md)

The firmware source is in `espsoup/`. Tagged source and pinned build instructions match the firmware in the offline installer.

> SignalScout is a receive-only awareness tool. Detections are estimates, not proof of a drone, and digital/control-link identification is experimental.

## Credits and license

The radio backend, FFT and capture engine derive from [ESPsoup](https://github.com/pit711/espsoup-firmware) by Peter Holzhauser and contributors, based on [ESPARGOS ESP-SDR](https://github.com/ESPARGOS/esp-sdr). Their GPL-3.0-or-later source notices, [LICENSE](espsoup/LICENSE) and [NOTICE](espsoup/NOTICE) are retained.

The LCD video renderer adapts the earlier NM-CYD-C5 port of **C5VRX by Twotoz and the C5VRX contributors**, based on upstream commit `8b60fef0f43f43a5305d941568c5975386867fc0`: [canonical source](https://github.com/Twotoz/C5VRX), [official website and Discord invite](https://twotoz.github.io/C5VRX/). It reuses snapshot FM discrimination, sync timing and grayscale line placement, with provenance and changes recorded in [recovered sources](docs/reused-sources.md). SignalScout is an independent project. The combined firmware uses [GPL-3.0-only](LICENSE). See the original [C5VRX branding terms](licenses/C5VRX-branding.md) and [component notices](docs/reused-sources.md).

Inter font assets retain their [SIL Open Font License](tools/fonts/OFL.txt), also included beside the generated atlas.
