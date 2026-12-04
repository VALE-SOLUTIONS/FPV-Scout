# Build SignalScout

Use [ESP-IDF 6.0.2](https://github.com/espressif/esp-idf/tree/7101770dc6db2667b3c477cc31365dd1acd6db4e) at commit `7101770dc6db2667b3c477cc31365dd1acd6db4e`, with its recursive submodules and ESP32-C5 tools installed. The 1.19.0 release uses Rust 1.100.0 and Espressif's RISC-V GCC 15.2 toolchain (`esp-15.2.0_20251204`). Put Cargo on PATH in the activated ESP-IDF shell. CMake builds the core offline from the committed lockfile.

Run from the repository root in PowerShell.

```powershell
rustup target add --toolchain 1.100.0 riscv32imac-unknown-none-elf
$env:RUSTUP_TOOLCHAIN = '1.100.0'
New-Item -ItemType Directory -Force build-scout
Copy-Item firmware/sdkconfig.scout build-scout/sdkconfig
$config = (Resolve-Path build-scout/sdkconfig).Path
$build = Split-Path $config
$defaults = 'sdkconfig.defaults;sdkconfig.defaults.esp32c5;sdkconfig.defaults.cyd-c5'
idf.py -C espsoup -B $build -DIDF_TARGET=esp32c5 "-DSDKCONFIG=$config" "-DSDKCONFIG_DEFAULTS=$defaults" -DSCOUT_VIDEO_PROBE=OFF build
```

### Waveshare ESP32-C5-LCD-1.47 (experimental)

The same source builds for the Waveshare 1.47" board (ESP32-C5HF4, 4 MB flash, no PSRAM, 172 x 320, no touch). Add its defaults file:

```powershell
$defaults = 'sdkconfig.defaults;sdkconfig.defaults.esp32c5;sdkconfig.defaults.cyd-c5;sdkconfig.defaults.waveshare-c5-lcd147'
idf.py -C espsoup -B build-waveshare -DIDF_TARGET=esp32c5 "-DSDKCONFIG=build-waveshare/sdkconfig" "-DSDKCONFIG_DEFAULTS=$defaults" -DSCOUT_VIDEO_PROBE=OFF build
```

Controls: BOOT short press = next page; hold ~1 s and release = the page's left button; hold 2 s = its right button (on the menu: rotate the screen). An optional rotary encoder (A IO15, B IO27, push TX/GPIO11) turns pages and scrolls the Signal Log. Without PSRAM there is no scan-page waterfall or fullscreen video. To flash, hold BOOT, tap RESET, release BOOT, then `esptool --before no-reset --after watchdog-reset write-flash @flash_args`.

### Waveshare ESP32-C5-Touch-LCD-1.69 (experimental)

The Waveshare 1.69" touch board (ESP32-C5HR8, 8 MB PSRAM, 16 MB flash, 240 x 280, CST816S touch) runs the full touch UI, with voice alerts, tones and Geiger clicks on its speaker (ES8311 codec), the PWR key (screen off / hold 3 s to power off) and a LiPo charge indicator from its BQ27220 fuel gauge. It has no RGB LED:

```powershell
$defaults = 'sdkconfig.defaults;sdkconfig.defaults.esp32c5;sdkconfig.defaults.cyd-c5;sdkconfig.defaults.waveshare-c5-touch169'
idf.py -C espsoup -B build-ws169 -DIDF_TARGET=esp32c5 "-DSDKCONFIG=build-ws169/sdkconfig" "-DSDKCONFIG_DEFAULTS=$defaults" -DSCOUT_VIDEO_PROBE=OFF build
```

The output contains `signal_scout.bin`, `bootloader/bootloader.bin` and `partition_table/partition-table.bin`. Build timestamps and image metadata can differ between machines. See the [release flash layout and checksums](../firmware) and the [offline installer build](../tools/offline-flasher).

In an MSVC Developer Command Prompt with Cargo on PATH, run `tools\test_rust.cmd`. With a host C compiler available, also run `python tools/test_navigation_runtime.py` and `python tools/test_signal_log_storage.py`. Install the image-test dependency with `python -m pip install -r tools/requirements-fonts.txt` before running `python tools/test_wallpaper.py`. See [validation](validation.md) for the hardware checks.
