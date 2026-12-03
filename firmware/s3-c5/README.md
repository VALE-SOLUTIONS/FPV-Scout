# SignalScout S3-C5 firmware

Separate experimental ESP-IDF images for the Waveshare S3 1.69-inch touch board
and C5 Mini. Read the [guide](../../docs/s3-c5.md) and
[validation notes](../../docs/s3-c5-validation.md) before flashing.

- `s3/`: ESP32-S3, 16 MB flash / 8 MB octal PSRAM; original main UI/core,
  persistent battery/link status, 2.4 GHz scanning, Control Links, Remote ID,
  selectable Classic/Cricket/Scritch/Warble/Ticking voices and pairing settings.
- `c5/`: ESP32-C5HF4 Mini, 4 MB flash / no PSRAM; 5.8 GHz sweeps and remote IQ.

The current S3 image was flashed and hash-verified on the original 1.69-inch
display. Its shared status bar puts measured battery voltage at the top right
on every page. Sound-pack previews and reboot persistence still need device
checks. Initial Auto pairing,
Confirm-once pairing, saved-peer reconnect and wireless raw-IQ transfers have
been exercised. The S3 UI includes release-based touch, Back/Spectrum/Log
swipes, a translucent interaction wash and persistent voltage/link status.
See the validation notes for limits and remaining physical checks. Battery is
measured voltage, not a charge-percentage estimate. SD and wired Composite
output hardware are absent; the one-way UART link has not been wired.

Use esptool 5.x from each target folder, with the actual USB port:

```powershell
# s3/
python -m esptool --chip esp32s3 --port COM32 --baud 460800 --after watchdog-reset write-flash '@flash_args'
# c5/
python -m esptool --chip esp32c5 --port COM39 --baud 460800 --after watchdog-reset write-flash '@flash_args'
```

C5 may need BOOT held while reconnecting USB before a flash. Each `flash_args`
file supplies target-specific offsets. Do not interchange images. SHA256SUMS
covers the three binary files. Private full-flash backups are excluded.
