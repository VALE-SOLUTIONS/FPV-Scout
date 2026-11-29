/* Burst capture uses only the top 64 KiB dump bank, never the continuous ring. */
ASSERT(_iram_end <= 0x403c0000, "S3 snapshot overlaps IRAM")
ASSERT(_data_end <= 0x3fcd0000, "S3 snapshot overlaps data")
ASSERT(_bss_end <= 0x3fcd0000, "S3 snapshot overlaps BSS")
