# Waveshare ESP32-S3-Touch-AMOLED-2.06

Experimental FPVScout target: 410 x 502 CO5300 QSPI AMOLED, FT3168 touch,
32 MB flash and 8 MB PSRAM. Reuses the S3 main UI, local 2.4 GHz receiver,
optional C5 remote 5.8 GHz receiver, log, pairing and sound controls.
The logical UI is scaled inside a 24-pixel margin on every edge; touch uses
the inverse inset mapping in portrait and landscape. Margin touches are ignored. A dedicated status strip keeps voltage and C5 state
clear of page controls.

## Build

Use ESP-IDF 6.0.2 with its ESP32-S3 tools, from `espsoup`:

```powershell
idf.py -B build-amoled206 -DIDF_TARGET=esp32s3 -DSCOUT_DUAL=ON `
  '-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.esp32s3;sdkconfig.defaults.scout-s3;sdkconfig.defaults.scout-amoled206' build
```

Save and verify a full 32 MB backup of the intended board first. The factory
application is replaced. Target outputs supply their own flash offsets; use
`flasher_args.json` / `flash_args`. Do not use the 1.69-inch image or its display
pin initialization on this board. The 1.69 target remains the default S3 board.

## Wiring a C5 receiver (optional)

![C5 receiver to AMOLED 2.06 wiring](img/c5-to-amoled206-wiring.svg)

The watch has no GPIO header. Use Waveshare's reserved debug pads on the back:
U0RXD = GPIO44, U0TXD = GPIO43, GND, VBUS and VCC3V3. The S3 firmware reads the
one-way sweep link on GPIO44 (`CONFIG_SCOUT_LINK_RX`) and the C5 sends on GPIO11
(`CONFIG_SCOUT_LINK_TX`).

| C5 board | C5 pin | Watch pad |
| --- | --- | --- |
| Seeed XIAO ESP32-C5 | D6 / TX / GPIO11 | U0RXD / GPIO44 |
| ESP32-C5 SuperMini or NiceMCU C5 Mini | pin marked 11 / TX | U0RXD / GPIO44 |
| any | GND | GND |

- Disconnect power and the battery before soldering to the pads.
- Never connect a C5 output to GPIO43; it is the watch's TX.
- The wire carries 2.4/5.8 GHz sweep reports only. Analog video and digital
  checks still need the wireless (paired) link, so pair the C5 as well.
- Power: give the C5 its own USB supply. Feeding the C5's 5V pin from the watch's
  VBUS pad is untested: VBUS is only known to be live while the watch is on USB,
  and the watch battery's current headroom for a C5 radio is unknown.
- The XIAO needs its U.FL antenna fitted. Its pinout is from the Seeed wiki.
  No published SuperMini pinout was found; check the silkscreen for GPIO11.
- Flash the C5 with the `scout-c5` dual image (`firmware/s3-c5/c5`). It fits the
  4 MB SuperMini and the 8 MB XIAO.
The C5 can also be updated over the paired link from the watch: see
[Updating the C5 over the link](s3-c5.md#updating-the-c5-over-the-link).

## Optional vocal warnings

Open Home -> Sound (or Settings -> Geiger sound). `Voice: Off/On` saves a
separate voice preference; `Test` explicitly plays a sample even with voice
off. Default is Off. Signal clicks have their own existing mute/pack controls.
Voice playback takes priority over signal clicks and runs in an I2S task.
No microphone recording, network speech service or voice cloning is used.
Samples are locally synthesized with Kokoro `af_heart` at 24 kHz, mono, PCM16.
The neural model runs on the PC during asset generation, not on the ESP32.
Only the finished clips are embedded, so device playback stays offline.

Callouts cover low battery (<=3.40 V), critical battery (<=3.25 V), a previously
connected paired C5 missing for >=3 seconds, confirmed analog video, digital
radio activity, control-link activity, and recent Remote ID reports. They
report receiver observations, not threat, identity assurance, bearing or range.
Invalid/missing battery measurements do not generate low-battery warnings.
Critical battery has the highest scheduling priority; repeats are limited to
30 seconds for critical battery and 60 seconds for each other category. A
bounded playback queue drops excess requests rather than accumulating speech.
This experimental annunciator is not a flight instrument or safety system.

USB diagnostics: `UI VOICE?`, `UI VOICE 0`, `UI VOICE 1`, `UI VOICE TEST`,
`UI BATTERY`, `UI FRAME` (native RGB565 panel image).

## Hardware sources and reuse

Official Waveshare examples pinned to revision
`3de8684cc3b27a8b6aa920157ecf399287528181`:
https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06

- QSPI panel pins and initialization: factory BSP
  `examples/factory/components/waveshare__esp32_s3_touch_amoled_2_06`.
- ES8311 driver: `examples/arduino/examples/08_ES8311`, original Espressif
  Apache-2.0 notices retained. Only its bus-access functions are adapted to
  the existing ESP-IDF I2C-master bus; codec initialization follows the example.
- AXP2101 battery ADC fields: vendor XPowersLib and board schematic.
  Charger/power-rail settings are retained; only voltage measurement channels
  are enabled. Unconnected battery reports unavailable, not a nominal voltage.

## Validation

Host tests cover every physical pixel's inverse mapping in both orientations,
bounds, missing battery, warning priority and cooldowns, and link-loss grace.
Hardware flash, UI, audio and physical touch checks are tracked separately;
passing host tests is not acoustic or RF classification validation.

### Device checks for this revision

- Full 32 MB original flash backup matched the device digest before any write.
- Initial bootloader, partition and app writes and final app-only update each
  passed flash-hash verification; 1,867,360-byte app fits the 3 MB partition.
- Hardware reported panel 410x502, touch address 0x38, PMU 0x34, calibrated PMU
  battery voltage around 4.13 V, UI ready and zero raw capture errors.
- Native framebuffer confirmed Audio controls, Off/On and Test buttons, and
  status labels inset from the rounded corners.
- An injected tap on the rendered Voice button enabled it. A reboot reported
  `voice=1`; voice was then turned Off and remained Off after the final update.
- Explicit preview reached the playback task (`played=1`, `dropped=0`) with no
  codec/I2S driver error. Physical audibility, voice quality, real finger touch
  and external-meter battery accuracy still require user confirmation.
- The standalone S3 scans 2.4 GHz. 5.8 GHz requires the existing optional C5
  remote receiver; this board has not been paired with one in these checks.

Regenerate PCM with `tools/make_betty_voice.ps1` (Node.js/npm), or run
`npm ci` and `node generate.mjs` in `tools/natural_voice`. The first run downloads
the model into the ignored local cache. The generated files are raw 24 kHz
PCM16 mono, not WAV containers. Library dependencies are locked.

The board has a physical SD slot, but this initial port retains the common
S3 build's disabled SD/export/wallpaper backend. No SD-card functionality,
continuous video performance or real-transmitter identification is claimed.
Shared S3 UI/render and touch-filter host regressions also passed. A USB-injected
Back tap returned from Audio to Home, where the display was left.


### Natural voice and clipped-edge update

The original desktop voice samples were replaced with Kokoro-82M-v1.0-ONNX
q8, voice `af_heart`, using kokoro-js 1.2.1. The model runs locally on the build
PC and its weights are not part of the firmware or source package. Sources:
https://github.com/hexgrad/kokoro/tree/main/kokoro.js
https://huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX
https://huggingface.co/hexgrad/Kokoro-82M

The generated sample manifest records text, sample count and normalization.
Every embedded clip was checked against the PCM file and the app remains
within the 3 MB partition. The output codec and tone generator now use a
matching 24 kHz rate. Model/runtime caches and preview WAVs are git-excluded.

Following the operator's report of clipped edges, the whole UI now sits inside
24-pixel outer margins rather than only moving the top status labels. Both
orientations map touch back into this safe rectangle; the margin carries the same full-screen background
and ignores touch. Exhaustive viewport tests include all physical pixels,
margin rejection and logical corner coverage.


### Full-panel background refinement

The operator confirmed that the neural voice sounds good and the controls fit
inside the margins. The outer area now uses the same background color as the
UI, filling all native 410 x 502 pixels instead of showing black gutters.
Controls and touch keep their verified inset geometry; the voice is unchanged.

The full-background refinement built and flashed with a verified app hash.
A native framebuffer check verified every outer-margin pixel matches the UI
background, with no black gutters. Device UI remained ready with zero raw
capture errors. The operator confirmed the neural voice sounds good and the
inset controls fit. Existing Voice On, muted clicks and Warble preferences
were retained; physical edge-to-edge appearance is for the operator to assess.


### Centered voltage and percentage bar

The all-page status strip now centers battery voltage and places a graphical
battery-fill bar and percentage at the top right, with C5 state at the left.
Touch hints temporarily use the left label so they cannot cover the voltage.
The AXP2101 register 0xA4 supplies the estimated charge percentage, matching
XPowersLib getBatteryPercent(); it is not inferred from battery voltage.
Missing/stale battery data, gauge-read errors or out-of-range percentages show
`--%` with an unfilled outline. The PMU percentage is an estimate, not a
capacity calibration or external measurement.

Host tests passed for 0-100% fill, invalid/missing percentages and clipped
render bounds, plus the shared battery/link/audio suite. The new firmware
flashed with a verified hash and reported battery 4.133 V, estimated 100%,
UI ready and zero raw capture errors. The native framebuffer confirmed the
centered voltage and right battery bar fit without overlapping other labels.

Prebuilt board-only images are in `firmware/amoled206`. Their checksums and
flasher arguments are included. Personal wallpaper files, model/runtime
caches, raw capture data and the private original-flash backup are excluded.
