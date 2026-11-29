# FPVScout S3-C5 firmware

These are separate experimental images for the dual-radio branch. Full wiring,
controls, build instructions and limits: [S3-C5 guide](../../docs/s3-c5.md).
Observed checks: [validation](../../docs/s3-c5-validation.md).

- `s3/`: Waveshare ESP32-S3-Touch-LCD-1.69, 16 MB flash / 8 MB PSRAM.
- `c5/`: ESP32-C5HF4 Mini, 4 MB flash / no PSRAM.

Back up before replacing firmware. Use esptool 5.x. From the respective folder:

```powershell
# In s3/, with the S3's actual USB port:
python -m esptool --chip esp32s3 --port COM32 --baud 921600 write-flash '@flash_args'
# In c5/, with the C5's actual USB port:
python -m esptool --chip esp32c5 --port COM39 --baud 921600 write-flash '@flash_args'
```

The target-specific `flash_args` files include the correct offsets. S3's
bootloader starts at `0x0`; C5's starts at `0x2000`. Each application starts
at `0x10000`. The SHA256SUMS files cover each binary. These are not images for
the RockBase NM-CYD-C5 all-in-one board.
