SignalScout for Waveshare ESP32-S3-Touch-AMOLED-2.06 only
32 MB flash, CO5300 410x502 QSPI panel and FT3168 touch.
Voice warnings: Home -> Sound -> Voice Off/On; Test explicitly previews speech.
Voice defaults Off for a fresh installation. Saved settings survive reboot.
This update preserves the current Voice On setting. Existing Geiger mute is separate.
Callouts use a natural Kokoro af_heart neural voice, generated on the PC.
Finished clips play offline at24kHz with no microphone recording.
The background fills the full native410x502 panel. Controls have24pixel safe
margins to prevent clipped edges; touch maps to the inset area.
Battery voltage is centered at the top. The top-right fill bar and percentage
use the onboard AXP2101 charge estimate; unavailable values show --%. 5.8 GHz requires an optional paired C5 receiver.
This port was flashed and checksum verified on COM14. Software reports UI ready,
valid battery around 4.13V and zero raw capture errors. Voice test reached playback
with no driver error; physical audibility and finger touch need user confirmation.
Physical SD slot is not enabled in this initial S3 port.

Install from this folder using esptool 5.x and the actual board port:
python -m esptool --chip esp32s3 -p COM14 --baud 921600 --after watchdog-reset write-flash --flash-mode dio --flash-size 32MB --flash-freq 80m 0x0 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0x10000 signal_scout.bin

A complete 32MB original flash recovery image was saved and device-digest verified
before flashing. It is private and deliberately excluded from this firmware package.
