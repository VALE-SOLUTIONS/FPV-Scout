# FPVScout S3-C5 validation

Initial bring-up: 2026-11-29. This records observed results, not an RF calibration.

## Passed

- ESP-IDF 6.0.2 builds for both targets, with the matching Xtensa and RISC-V
  15.2 toolchains. The expanded S3 app uses a 3 MiB partition; C5 keeps 1 MiB.
- Linker guards keep static data and code outside each chip's RF dump bank;
  heap reservations exclude the same banks. This build uses bounded snapshots,
  not the continuous capture ring.
- Host protocol tests: known CRC vector, packet serialization/validation,
  fragmented and corrupted stream recovery, 50,000 garbage input bytes with
  interspersed valid packets, bounds, missing bins, band limits and timeout.
- Host sweep tests run the actual `scan.c` using synthetic IQ plus a host DFT:
  frequency sign, amplitude, all 120 display bins, both RF band edges and failed
  acquisitions. These tests do not validate hardware sample-rate accuracy.
- Backups saved privately before flashing: S3 full 16 MiB original flash and
  C5 Mini full 4 MiB original flash. Backups are not committed to this repository.
- Both boards flashed with their respective bootloader, partition table and
  app images. Esptool verified written hashes and reset both boards.
- S3 native-USB runtime: advancing sweep counters, zero capture errors and
  local RF sample peaks. Typical reported sweep time was around 9 ms; sweeps
  including screen refresh work took longer (one observed 50 ms).
- C5 Mini native-USB runtime: advancing sweep counters, zero capture errors,
  approximately 300 ms per full 30-center sweep.
- Without wiring, S3 reports `C5=WAIT remote_seq=0` while its own sweeps continue.

Representative USB records from separately running boards:

```text
SCOUT esp32s3 seq=2134 sweep_us=8999 errors=0 peak=2421 level=-17 C5=WAIT remote_seq=0
SCOUT esp32s3 seq=2270 sweep_us=50267 errors=0 peak=2464 level=-32 C5=WAIT remote_seq=0
SCOUT esp32c5 seq=77 sweep_us=299903 errors=0 peak=5394 level=-17
SCOUT esp32c5 seq=84 sweep_us=300001 errors=0 peak=5753 level=-17
```

These peak values demonstrate nonempty IQ-derived output. They do not identify
the RF sources or establish receiver sensitivity or frequency calibration.

## Expanded S3 UI checks

- User confirmed that the initial dual-band display looked good before this
  expanded UI revision. The eight-page renderer is also host-tested with pixel
  guard sentinels and previewed using synthetic signal/Remote ID records.
- UI host tests passed navigation hitboxes, hold/view changes, preference and
  saved-log validation, repeat-triggered logging, rollover, detail navigation,
  confirmation before clearing and 10,000 varied touch coordinates.
- Remote ID C port passed the original Beacon, NAN, legacy BLE and extended
  BLE fixtures, including malformed/truncated input rejection.
- Control C port passed SF5–SF8 synthetic LoRa chirps, both supported OFDM
  timing profiles, constant-carrier and noise rejection. The full S3 16 MS/s
  mixer/FIR/decimation path was tested with synthetic raw IQ too.
- Expanded firmware written and esptool hash-verified on the S3. Latest app
  size: 925504 bytes, fitting its 3 MiB partition.
- On-device USB coordinate-input tests exercised Home/Spectrum navigation and
  hold/resume. These use the same input handler as touch but do not substitute
  for checking the physical touch sensor.
- All four saved settings and the signal-log count survived a confirmed
  firmware restart (boot counter advanced from 8 to 9). Defaults were restored
  afterward: Home startup, both plot types, peak hold on, +12 dB log threshold.
- Remote ID entered/left listening twice. Both Wi-Fi and BLE windows were
  observed, with `rid_error=0`; ambient packet counters reached 134 Wi-Fi
  management frames and 74 BLE reports. Those were ordinary frames, not evidence
  that an aircraft Remote ID broadcast was present.
- Internal heap after two complete Remote ID visits was stable within normal
  small allocator variation (187235 and 187239 bytes free after shutdown).
- Control mode completed six scan passes with zero capture errors; raw local
  sweeps resumed on return to Home. No known control transmitter was supplied.
- The S3 was left on Home with no hold active and preferences saved.

## Deferred or still pending

- User confirmation of physical touch and final-page readability on the device.
- Connect C5 GPIO11 to S3 GPIO44 and common GND, then confirm advancing remote
  sequence counters and both live bands together on the screen.
- Unplug/reconnect the C5 signal wire and confirm OFFLINE/live recovery on the
  actual screen while the S3 continues scanning.
- Known RF source / signal generator checks of actual passband, sample rate,
  sensitivity, gain behavior and frequency/amplitude accuracy on these boards.
- Known ELRS/DJI control and real Remote ID broadcasts through the complete
  physical RF-to-classifier/decoder path. Synthetic decoding and ambient frame
  reception passed; that does not establish field detection performance.
- C5 work was explicitly deferred by the user during UI development. Its first
  runtime sweep log was healthy, but later USB read/write attempts timed out.
  The UART link was never wired or validated. The C5 build was compile-checked
  after shared-source changes, but that refreshed image has not been flashed.

No RF performance or signal-identity claims are made from ambient peaks alone.
Analog video and SD features remain outside the compact S3 port.
