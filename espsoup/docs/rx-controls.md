# Receive controls (ESP32-C5)

Protocol 6 advertises `RXLIMITS` in `CAPS`. Query `LIMITS?` after `INFO` for:

- `gain`: `[minimum, maximum, step]` in PHY table indices.
- `bandwidth`: `[minimum, maximum, step, default]` in MHz.
- `rates`: supported nominal sample rates in samples/second.
- `bits`: supported precision per I/Q component.

Hardware AGC is the default; manual gain indices are not absolute gain in dB.

## Gain implementation

The gain maximum comes from the C5's calibrated PHY gain-table setup.

## Bandwidth implementation

`BANDWIDTH <MHz>` interpolates the C5's capacitor-code curve in
`main/common/rx_bandwidth.h`: approximately 11–48 MHz, BBTOP registers 6/7, two PHY
modes, 6-bit codes. Zero selects the widest setting, not filter bypass. Out-of-range
requests are rejected.

The register mapping uses BBTOP block 0x67, I2C host 1. Capture code preserves
unrelated bits and restores calibrated registers before transfer or retuning,
including on capture errors.

These are approximate receive-path noise widths. Board calibration, operating
conditions and digital filtering affect them; they do not guarantee alias-free
reception at every sample rate. The C5 uses PHY mode 0 for 11–23 MHz and mode 1
for 24–48 MHz or open. Changing modes runs the complete channel calibration,
including PBUS analog-control tables; retuning preserves the chosen mode. Its
curves include the digital-filter response.

## Extended tuning

The C5 advertises `TUNEEXT` and answers `RANGE?` with `RANGE 100 6000 1`: every
integer MHz from 100 through 6000 is accepted for an attempt. Fractional MHz and
values outside that software range are rejected. `main/common/rx_tuning.h` defines
the limits. PLL lock is not a condition for accepting a tuning command.

Out-of-channel requests calibrate on a standard channel before direct PLL
programming: 2412 MHz or 5180 MHz, selecting the 5 GHz path above 3000 MHz,
matching the pinned PHY's band selection. The direct path uses
`phy_set_rf_freq_offset` with the calibrated crystal selector (`phy_param[49]`);
the C5's `phy_set_freq` re-enters channel conversion and is deliberately bypassed.
Above 3000 MHz the Wi-Fi driver channel path is the default (`TUNEM`, see
[C5 extensions](espsoup-c5.md#tuning-tunem)).

The browser negotiates the range and uses it for text entry and spectrum
click-to-tune. An informational warning appears outside 2400–2483.5 MHz and the
5150–5895 MHz Wi-Fi band. This never blocks tuning. RF accuracy and PLL lock
across the extended range are not verified.

All advertised rates are nominal. Capture timing and payload checks do not
replace independent RF/sample-clock calibration.
