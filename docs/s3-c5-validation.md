# S3-C5 validation

## Current revision

The firmware now uses the original main UI/core on the S3, a wireless C5
snapshot/sweep backend, two startup pairing modes, band-specific Geiger audio,
and a persistent measured-battery / connection strip. Hardware results below
must be read with their revision context.

## Passed host checks

- UART framing: CRC reference vector, decode, truncation, resynchronization,
  50,000 malformed/random bytes, stale timing, missing bins and frequency bounds.
- Actual sweep FFT path with mocked radio/DFT: tone direction, amplitude, bin
  mapping, all 120 display bins, range edges and capture failures.
- UI state/renderer: navigation, held plots, confirmation, log rollover,
  preference validation, framebuffer guards and 10,000 touch coordinates.
- Original main navigation: calibration workflows and persistence, menu RF
  ownership handoffs, startup selection, fullscreen video and LQ rechecks.
- Original signal-log storage: reboot/first/last/lost times, archive collisions,
  SD failures and clearing only after verified export.
- C Remote ID parser against the original Wi-Fi Beacon/NAN and Bluetooth
  legacy/extended fixtures, with malformed-input rejection.
- RF classifiers: SF5–SF8 synthetic chirps, S3 native 16-to-2 MS/s DDC,
  OFDM profiles including Avatar, noise and constant-carrier rejection,
  original broad-band shape classifier and null quality pointers.
- Original C analog detector and video decoder: PAL/NTSC, both polarities,
  noise, tone rejection, lock/resume, progressive fields, picture reconstruction,
  impulse rejection and format stability in both orientations (assertions enabled).
- Pair window boundary at exactly 3000 ms; packet bounds/truncation/CRC;
  IQ20 packing and in-place unpacking; battery stale/error/range handling;
  complete portrait/landscape viewport coordinate bounds; Geiger pitch,
  rate, fairness, mute, stale-data stop and temporary test tones.

## Hardware evidence

- Original flash contents were backed up privately before recovery/flashing.
- Initial C5 independent 5.8 GHz sweeps ran around 300 ms with zero errors.
- Earlier compact S3 UI: user confirmed physical touch and readability;
  USB-driven navigation and four preferences survived an actual reboot.
  Two Remote ID visits observed ordinary Wi-Fi and BLE reports with no listener
  errors; those were not aircraft Remote ID detections. Six control passes had
  zero capture errors. These results predate the original-main adapter.
- First wireless C5 image was flashed and hash-verified, then its bounded
  capture revision was flashed and hash-verified. Runtime reported roughly
  260 ms sweeps, zero capture errors and link initialization error zero.
- Original-main S3 image (before the battery/status-strip additions) was
  flashed and hash-verified. Main UI initialization succeeded. A DDC adapter
  success-contract mismatch observed during this run was fixed afterward.
- After the user powered both boards together, Auto pairing saved the peer
  on both boards, and the S3 received 40 changing C5 sweep reports. Saved peer
  state was present in subsequent serial reads. This establishes initial
  pairing/report delivery, not a sustained reliability qualification.
- Native USB intermittently stopped accepting reads/writes on the C5 during
  continued tests. Reconnecting restored it. Packet-mode PHY restoration and
  packet-window handling were revised; the latest revision still needs the
  two-board reliability run recorded below.

- Final S3 UI/style build was flashed and hash-verified (1031120 bytes).
  Ten actual panel framebuffers were captured: Home, Analog, Digital/Spectrum,
  Control, Remote ID, Log, Settings, Calibration, Pairing and Geiger. Home,
  Settings, Analog, Remote ID, Pairing and Sound were visually inspected.
- Battery/status-strip S3 build was flashed and hash-verified. Actual LCD
  framebuffer was captured and inspected: the strip and main Settings controls
  do not overlap. The calibrated ADC reported 4056 mV, error zero. This is an
  electrical reading, not meter calibration or proof of an attached battery.
- Original-main Control Links completed a full pass with zero capture errors
  after correcting the DDC boolean success contract. Native raw sweeps also
  continued with zero errors. No known control transmitter was supplied.

## Pending hardware validation

- Flash C5 and verify the final ESP-NOW state restoration/link-transition
  revision. The S3 has this revision; C5 awaits its BOOT reconnect.
- Confirm-once pairing, saved-peer reconnection and two-sided forget behavior.
- Sustained dual-band sweep delivery and wireless raw-IQ snapshot transfer.
- Battery voltage against a meter, both battery and USB operation; physical
  sound pitch/volume and status-strip readability in both orientations. Both
  software sound-test buttons were exercised without a driver error; no audio
  measurement or user listening confirmation was available.
- Known RF sources for analog PAL/NTSC, digital/control waveform matches and
  actual aircraft Remote ID through the full physical receive path.
- Wired UART link, which has never been physically connected.

No sensitivity, calibrated RF power, detection range, field classification,
continuous-video performance, or security certification is claimed. SD and
wired composite output require hardware absent from this board.
