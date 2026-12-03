idf_build_get_property(scout_dual SCOUT_DUAL)
if(scout_dual)
    # The headless C5 Mini (sdkconfig.defaults.scout-c5 + scout-headless): scanner without a screen.
    # (the early requirements pass runs before sdkconfig exists: CONFIG_ values are only checked after it)
    if(NOT IDF_TARGET STREQUAL "esp32c5" OR (NOT CMAKE_BUILD_EARLY_EXPANSION AND NOT CONFIG_SCOUT_HEADLESS))
        message(FATAL_ERROR "SCOUT_DUAL builds the headless C5 Mini: ESP32-C5 with sdkconfig.defaults.scout-headless")
    endif()
    set(dual_sources "scout_dual/headless.c" "scout_dual/radio.c" "scout_dual/scan.c" "scout_dual/battery.c")
    set(dual_deps esp_phy esp_wifi nvs_flash esp_timer esp_driver_uart esp-dsp mbedtls esp_partition app_update esp_driver_gpio esp_adc esp_driver_rmt)
    idf_component_register(SRCS ${dual_sources}
        PRIV_INCLUDE_DIRS "scout_dual" "common" "../components/cyd_c5" "../components/cyd_c5/include" "families/c5_c6_c61"
        REQUIRES ${dual_deps})
    target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-function)
    target_link_options(${COMPONENT_LIB} INTERFACE
        "-T${CMAKE_CURRENT_LIST_DIR}/scout_dual/${IDF_TARGET}_guard.ld")
    return()
endif()
# ESP32-C5 only (other chips were dropped on 2026-12-03 until the C5 is mastered; see git history).
if(NOT IDF_TARGET STREQUAL "esp32c5")
    message(FATAL_ERROR "This tree builds only for the ESP32-C5 (idf.py set-target esp32c5)")
endif()

option(SAMPLE_RATE_PROBE "Build volatile hardware sample-rate diagnostics (never package)" OFF)
option(RING_PROBE "Build bounded experimental ring diagnostics (never package)" OFF)
option(C5_GAP_PROBE "Build C5 dump-bank gap diagnostics (never package)" OFF)
option(SCOUT_VIDEO_PROBE "Enable wired video frame readback for bench testing" OFF)
set(probes RING_PROBE SAMPLE_RATE_PROBE FILTER_REGISTER_PROBE C5_TUNE_PROBE C5_GAP_PROBE SCOUT_VIDEO_PROBE)

set(target_dir "targets/esp32c5")
set(sources "families/c5_c6_c61/receiver.c" "common/burst_serial.c" "common/spectrum_stats.c" "common/spectrum.c"
            "families/c5_c6_c61/composite/bench_hw.c")
# ESPsoup extensions: on-chip temperature sensor, PARLIO RX + GPIO for the gap-free capture path, GDMA
# (async memcpy) for the gap diagnostics; RockBase NM-CYD-C5 touch-screen UI (CONFIG_ESPSOUP_CYD_UI).
set(dependencies esp_phy esp_wifi nvs_flash esp_timer esp_driver_uart esp-dsp esp_driver_usb_serial_jtag
                 esp_driver_tsens esp_driver_parlio esp_driver_gpio esp_driver_dma esp_driver_pcnt cyd_c5 bt)
if(NOT DEFINED SCOUT_RUST_CORE AND CONFIG_ESPSOUP_CYD_UI)
    set(SCOUT_RUST_CORE ON)
endif()
if(NOT SCOUT_RUST_CORE)
    list(APPEND sources "families/c5_c6_c61/composite/bench.c"
         "families/c5_c6_c61/composite/cvbs.c" "families/c5_c6_c61/composite/patterns.c")
endif()

idf_component_register(SRCS ${sources}
    PRIV_INCLUDE_DIRS "common" "${target_dir}" "diagnostics"
    REQUIRES ${dependencies})

# Keep the linker guard beside the backend whose SRAM aperture it protects.
target_link_options(${COMPONENT_LIB} INTERFACE
    "-T${CMAKE_CURRENT_LIST_DIR}/${target_dir}/sram_guard.ld")
foreach(probe IN LISTS probes)
    if(${probe})
        target_compile_definitions(${COMPONENT_LIB} PRIVATE "${probe}=1")
    endif()
endforeach()

if(SCOUT_RUST_CORE)
    if(NOT IDF_TARGET STREQUAL "esp32c5")
        message(FATAL_ERROR "SCOUT_RUST_CORE requires ESP32-C5")
    endif()
    find_program(CARGO_EXECUTABLE cargo REQUIRED)
    set(rust_dir "${CMAKE_CURRENT_LIST_DIR}/../rust-scout")
    set(rust_out "${CMAKE_BINARY_DIR}/rust-target")
    set(rust_lib "${rust_out}/riscv32imac-unknown-none-elf/release/libsignal_scout_core.a")
    add_custom_command(OUTPUT "${rust_lib}"
        COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${rust_out}"
            "${CARGO_EXECUTABLE}" build --manifest-path "${rust_dir}/Cargo.toml"
            --target riscv32imac-unknown-none-elf --features device-bench --release --locked --offline
        DEPENDS "${rust_dir}/Cargo.toml" "${rust_dir}/Cargo.lock" "${rust_dir}/src/lib.rs"
                "${rust_dir}/src/composite.rs" "${rust_dir}/src/bench.rs" "${rust_dir}/src/digital.rs"
                "${rust_dir}/src/remote_id.rs"
        VERBATIM)
    add_custom_target(scout_rust_build DEPENDS "${rust_lib}")
    add_dependencies(${COMPONENT_LIB} scout_rust_build)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SCOUT_RUST_CORE=1)
    # The Rust archive follows libmain. Include the bridge object when libmain is scanned.
    target_link_options(${COMPONENT_LIB} INTERFACE "LINKER:--undefined=scout_bench_hw_open")
    target_link_libraries(${COMPONENT_LIB} INTERFACE "${rust_lib}")
endif()
