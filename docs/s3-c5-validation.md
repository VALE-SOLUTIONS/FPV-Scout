# S3-C5 validation

## Current implementation

Both boards have separate compiled firmware. The S3 uses the original main
UI/core with a measured-battery/link strip, touch/swipe handling, translucent
feedback, simplified Settings and band-specific sound. The C5 provides 5.8 GHz
sweeps and authenticated remote IQ snapshots over ESP-NOW.

## Passed host checks

- CRC reference vector, framing/truncation/resynchronization, 50,000 malformed
  bytes, missing bins and stale/range handling.
- Actual sweep FFT/bin pipeline using a mocked radio/DFT: frequency, amplitude,
  all 120 display bins, range edges and capture failures.
- UI framebuffer guards, navigation, preferences, confirmations, log rollover
  and 10,000 touch coordinates.
- Original main navigation/state machine, calibration and preference persistence,
  radio handoffs, fullscreen video and unstable-LQ rechecks.
- Original log storage: reboot/first/last/lost times, SD errors, archive collisions
  and clearing only after a verified export.
- Original C analog detector/video decoder: PAL/NTSC, polarity, noise, tone
  rejection, lock/resume, progressive fields, picture reconstruction and format
  stability in both orientations, with assertions explicitly enabled.
- Remote ID Beacon/NAN and Bluetooth legacy/extended fixtures plus malformed
  input rejection. No actual aircraft is implied by synthetic tests.
- SF5-SF8 chirps, the actual 16-to-2 MS/s DDC with 1600 output samples, OFDM
  profiles including Avatar, broad-band shape classification, noise/CW rejection
  and null-quality handling.
- Three-second pairing boundary, packet bounds/CRC, IQ20 packing/in-place
  unpacking, battery error/range/staleness, complete viewport coordinate bounds,
  Geiger pitch/rate/fairness/mute/staleness and temporary test tones.
- Actual contact-to-gesture pipeline: no tap before a swipe, release-only action,
  held contact and chatter suppression, directional boundaries, diagonal/short
  drag rejection, RGB565 tint endpoints and clamping.

## Hardware evidence

- Private full-flash backups were taken before recovery. They are excluded from
  source, firmware packages and GitHub uploads.
- Both gesture/link firmware targets were flashed and esptool verified their hashes.
  The newer sound-pack extension has a separate status below.
- Independent S3 2.4 GHz and C5 5.8 GHz sweep counters advance, with zero raw
  capture errors in the recorded bench runs. This is not calibrated sensitivity.
- Initial Auto pairing saved both peers and delivered 40 changing C5 sweeps.
- Confirm-once pairing was exercised on hardware after restarting both boards
  together. Both reported paired=1, online=1, mode=0, error=0. The handshake now
  retries, avoiding a missed one-shot request outside a C5 listening window.
- A saved pair reconnected after flashing/restarting only the S3 while the C5
  remained running. Reconfirmation and matched subsequent boot times were not
  required. Recorded C5 sequence counters continued advancing on the S3.
- Wireless IQ requests succeeded for 1024 samples at 40 MS/s and the maximum
  16380 samples at 20 MS/s; the complete assembled packet data passed CRC checks.
  A later intermittent timeout exposed retries restarting an unfinished stream.
  The current fix preserves an active stream's progress, retries a chunk when
  enqueue fails, and uses a bounded 1.2-second client deadline. Finger contact
  interrupts the wait so navigation remains responsive.
- The queued-RX radio transition fix removed the peer-channel mismatch errors
  seen in the earlier run. Subsequent recorded confirmation/snapshot runs had
  zero such errors. Packet delivery can still be lost between radio windows.
- Original-main Control Links completed passes with zero capture errors after
  fixing the DDC success contract. No known control transmitter was supplied.
- Earlier listener runs observed ordinary Wi-Fi management frames and BLE
  reports with no listener errors and stable heap after shutdown. These were
  not confirmed aircraft Remote ID messages.
- Calibrated battery ADC reported approximately 4.05-4.11 V with error zero on
  USB. This is a measured node voltage, not meter calibration, proof of an
  attached battery, charging-state detection or a state-of-charge percentage.
- Actual framebuffers were captured and inspected for the main screens,
  simplified Settings, translucent control feedback and Back-swipe preview.
  The persistent strip does not cover controls.
- USB-driven hardware navigation verified Settings shortcuts, Sound/Link Back
  behavior, Home Sound, Back gestures and Spectrum band change. Gesture
  directions/contact timing also passed host tests. The user confirmed that
  light taps/Back feel better and liked the tap cursor before swipe addition.
- Both software sound-test buttons ran without a driver error. No microphone
  measurement or user listening confirmation was available.

- Final device regression passed after the retry correction: saved-peer reconnect,
  simplified Settings/Log/Sound/Link routes, Back gestures and Spectrum band
  swiping, then three consecutive maximum-size wireless captures with valid
  CRCs. Both endpoints ended paired=1, online=1, error=0. The S3 was left on Home.

## Remaining physical checks

- Thumb-swiping feel in both orientations, actual log paging with stored events,
  acoustic pitch/volume, battery operation and voltage against a meter.
- Known analog/video, digital/control and actual aircraft Remote ID sources
  through the complete RF path. No field classification/range is established.
- Wired UART, which has never been physically connected.

SD/wallpaper/export and wired Composite output require hardware absent from
this board and are not represented as working. The wireless grayscale preview
has snapshot gaps and transport latency; no continuous-video or frame-rate
parity with the original local RockBase receiver is claimed.

## Sound-pack extension

Classic, Cricket, Scritch, Warble and Ticking are synthesized buzzer voices.
Host tests passed for distinct envelopes, separated low/high band ranges,
per-pack fairness, mute and stale-data behavior, chooser hitboxes and renderer
bounds. The S3 firmware compiled successfully. Selection/mute use NVS; the UI
provides per-band previews that temporarily bypass mute.

The current image, including the sound packs and a battery-status placement
update, was flashed and hash-verified on the original Waveshare 1.69-inch
board. USB diagnostics reported a valid 4.152 V battery reading, UI ready and
zero raw capture errors. An actual framebuffer capture confirmed the voltage
at the top right in the shared all-page status strip, with the C5 indicator
on the left. Battery voltage has not been compared with an external meter.
Sound-pack acoustic quality and per-pack preview/reboot persistence still
need device checks. The prior gesture/link validation remains evidence for
its own revision.
