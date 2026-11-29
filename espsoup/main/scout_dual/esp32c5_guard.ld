ASSERT(_iram_end <= 0x40820000, "C5 snapshot overlaps IRAM")
ASSERT(_data_end <= 0x40820000, "C5 snapshot overlaps data")
ASSERT(_bss_end <= 0x40820000, "C5 snapshot overlaps BSS")
