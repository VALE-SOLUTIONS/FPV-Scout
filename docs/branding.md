# SignalScout branding and compatibility

SignalScout is the current project name. New source builds produce
`signal_scout.bin`; the Rust package is `signal-scout-core`.

The rename preserves the original Git history, release tags, third-party
attribution, firmware bytes, flash offsets, settings and calibration data.
Prebuilt images have new filenames but retain their original checksums and
embedded metadata. They have not been rebuilt or reflashed for this rename.
Historical release downloads and versioned screenshots can show former branding.

Compatibility identifiers retained in code are the `FPV_SCOUT` serial status
prefix, the simulator's existing browser storage key, and the S3/C5 pairing
derivation string. Changing these would affect existing tools, saved settings
or paired devices. They are protocol/storage identifiers, not display branding.

Older tagged source uses the filenames that existed when that release was made.
Follow the instructions at the same tag when rebuilding a historical release.
