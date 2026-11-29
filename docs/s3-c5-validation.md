# FPVScout S3-C5 validation

Initial bring-up: 2026-11-29. This records observed results, not an RF calibration.

## Passed

- ESP-IDF 6.0.2 builds for both targets, with the matching Xtensa and RISC-V
  15.2 toolchains. Both application images fit their 1 MiB app partitions.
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

## Physical checks still pending

- User confirmation of the new UI's display, colors and HOLD/CLEAR touch controls.
- Connect C5 GPIO11 to S3 GPIO44 and common GND, then confirm advancing remote
  sequence counters and both live bands together on the screen.
- Unplug/reconnect the C5 signal wire and confirm OFFLINE/live recovery on the
  actual screen while the S3 continues scanning.
- Known RF source / signal generator checks of actual passband, sample rate,
  sensitivity, gain behavior and frequency/amplitude accuracy on these boards.

No RF performance or signal-identity claims are made from ambient peaks alone.
The other RockBase UI features remain outside this first compact dual-radio port.
