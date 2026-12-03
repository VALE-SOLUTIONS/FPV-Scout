# On-chip spectra (ESP32-C5)

`CAPS` advertises `SPEC SPECN SPECCAPS` only on enabled targets. Query
`SPECINFO?` before enabling a control. Its reply is `SPECINFO <JSON>`:

```json
{"continuous":false,"transports":["USB","UART"],"profiles":[[80000000,0,256,1,1,1],[80000000,0,512,1,1,0]]}
```

Each profile contains `[sample_rate_hz, rate_code, fft_bins, stride,
units_per_frame, continuous]`. The last field is optional for compatibility;
five-field profiles inherit the top-level `continuous` value. On the C5 every profile is a snapshot FFT
(`continuous` false), over native USB or UART.
Unsupported controls stay hidden.

Send `SPEC <milliseconds> <stride> <units_per_frame> <detector> <rate_code>
<fft_bins> [stats]`. When `CAPS` includes `SPECSTAT`, append `1` to receive
statistics alongside spectra (omitting it preserves the original protocol). Zero milliseconds runs until a stop byte; detector 0 means mean
power and 1 means maximum power. Use the parameters from the chosen profile.
Snapshots require stride 1.

The start reply is `SPEC <fft_bins> <sample_rate_hz> <unit_pairs> <MHz>`.
Binary frames follow. All integers are little-endian:

| Offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 4 | ASCII `SPC1` |
| 4 | 4 | Frame sequence |
| 8 | 8 | First sample index |
| 16 | 4 | Samples spanned by the frame |
| 20 | 2 | Completed FFTs represented |
| 22 | 1 | Flags: bit 0 maximum detector; bit 1 skipped processing; bit 2 prior output drop; bit 3 snapshot gaps |
| 23 | 1 | Gain metadata from the first I/Q word |
| 24 | 2 | Saturating cumulative frame-drop count |
| 26 | 1 | log2(FFT bins) |
| 27 | 1 | dB code multiplier (2) |
| 28 | N | Power codes in natural FFT order |
| 28+N | 4 | CRC32 of header and bins |

A power code represents `20*log10(power)` in the normalized Q15 FFT domain,
clamped to 0–255. The viewer converts this to dBFS using the Hann-window
normalization. Zero is a quantized floor, not evidence of absent RF energy.
Snapshot sample indices use elapsed wall time.

The end line has twelve decimal fields:

```
SPECEND status detail units pairs elapsed_us late_max work_max_cycles frames drops abandoned ffts stopped_by_host
```

Normal stops return status 0.
A host that stops reading can lose a partial frame and the end record when
bounded output timeouts expire. The decoder resynchronizes on CRC-valid frames
or an end record; if it cannot establish the end boundary, it marks the
connection failed and requires reconnecting. It must not issue ordinary
commands into that uncertain stream. Reconnection reacquires the serial lease.

`SPS1` statistics are optional 40-byte records, emitted approximately every
250 ms. They have a 36-byte little-endian body followed by its CRC32:

| Offset | Type | Meaning |
| --- | --- | --- |
| 0 | u32 | ASCII `SPS1` |
| 4, 6 | u16 | Core 0 / core 1 processing load, per mille |
| 8 | u16 | Fraction of samples analyzed by FFT, per mille |
| 10 | u16 | Bit 0: dual core; bit 1: core 0 assists FFTs |
| 12, 16 | u32 | Free internal heap / largest block before capture, bytes |
| 20, 24 | u32 | Cumulative abandoned work / dropped frames |
| 28, 30 | u16 | Maximum bank lateness in samples / output queue fill per mille |
| 32 | u32 | FFTs per second |

Load measures time spent processing captures, not general FreeRTOS CPU usage.
Snapshot coverage includes gaps between captures. The heap figures are taken
before interrupts are masked; they are not live allocator measurements.

The C5 advertises `DCT`: `DC?` queries the on-chip DC correction;
`DC 1` selects the default slow tracker (1/64 update per FFT), and `DC 0`
removes each FFT's instantaneous DC estimate. Both correct the Hann window's
adjacent bins. The tracker resets at each capture and can also suppress a
stationary signal exactly at the LO. The viewer's offset-LO setting moves the
frequency of interest away from this correction; “fill DC bins” only changes
the display. Raw I/Q captures retain their original behavior.

## Implementation constraints

The C5 uses snapshot FFTs: a safe continuous on-chip FFT path has not been
established here (the ESPsoup continuous dump modes in
[C5 extensions](espsoup-c5.md) are separate). Large transforms can skip
substantial processing work; the stream counters report it.

## Validation

All advertised rate/FFT/detector combinations were checked on the C5 over
native USB. Checks covered frame CRCs, command access after capture, host stops,
recovery from reader stalls, and switching modes in the browser. Alternate UART
wiring was not tested.

To repeat the profile check on an attached board, install `pyserial` and run:

```sh
python tools/check_spectrum.py --port /dev/ttyACM2 --milliseconds 3000 --stats
```

The tool does not flash firmware and emits a JSON report.
