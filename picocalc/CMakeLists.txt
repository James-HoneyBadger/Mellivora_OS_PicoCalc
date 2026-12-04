cmake_minimum_required(VERSION 3.13)

# Expect PICO_SDK_PATH in environment or cache.
include(pico_sdk_import.cmake)

project(mellivora_picocalc C CXX ASM)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../VERSION" MELLIVORA_VERSION LIMIT_COUNT 1)
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../REPOSITORY" MELLIVORA_REPOSITORY LIMIT_COUNT 1)
if (NOT MELLIVORA_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "VERSION must contain a semantic version (for example 2.5.0)")
endif()
string(REPLACE "." ";" MELLIVORA_VERSION_PARTS "${MELLIVORA_VERSION}")
list(GET MELLIVORA_VERSION_PARTS 0 MELLIVORA_VERSION_MAJOR)
list(GET MELLIVORA_VERSION_PARTS 1 MELLIVORA_VERSION_MINOR)
list(GET MELLIVORA_VERSION_PARTS 2 MELLIVORA_VERSION_PATCH)
if (NOT MELLIVORA_REPOSITORY MATCHES "^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")
    message(FATAL_ERROR "REPOSITORY must contain an owner/repository slug")
endif()

pico_sdk_init()

# Optional CYW43 PIO SPI clock divider override (integer part; SDK default 2).
# Raising it slows the bus, which is useful when RP2350 SPI transfers are
# marginal on a given board (slow joins, DMA aborts wedging the watchdog).
if (PICO_CYW43_SPI_CLOCK_DIV_INT AND TARGET cyw43_driver_picow)
    target_compile_definitions(cyw43_driver_picow INTERFACE
        CYW43_PIO_CLOCK_DIV_INT=${PICO_CYW43_SPI_CLOCK_DIV_INT})
endif()

option(MELLIVORA_WERROR "Treat compiler warnings as errors" ON)

set(MELLIVORA_SOURCES
    src/main.c
    src/lcd.c
    src/kbd.c
    src/sd.c
    src/fat.c
    src/syscall.c
    src/core1.c
    src/ramdisk.c
    src/metrics.c
    src/console.c
    src/audio.c
    src/pipe.c
    src/apps.c
    src/mapp.c
    src/ui/ui.c
    src/apps/app_shared.c
    src/apps/app_util.c
    src/apps/app_settings.c
    src/apps/app_editor.c
    src/apps/app_langs.c
    src/apps/app_productivity.c
    src/apps/app_games.c
    src/apps/app_system.c
    src/apps/app_builtins.c
    src/apps/app_tools.c
    src/apps/app_mpkg.c
    src/apps/app_hw.c
    src/apps/app_gfxbench.c
    src/apps/app_setup.c
    src/apps/text.c
    src/apps/hex.c
    src/apps/fs.c
    src/core/expr.c
    src/core/shell_parse.c
    src/core/path_util.c
    src/core/fatname.c
    src/core/simple_re.c
    src/core/glob.c
    src/core/textutil.c
    src/core/history.c
    src/core/datetime.c
    src/core/lfn.c
    src/core/json.c
    src/core/sha256.c
    src/core/mpkg.c
    src/core/theme_file.c
    src/core/mapp_image.c
    src/core/filehash.c
    src/core/gfx.c
    src/core/mixer.c
    src/core/launcher.c
    src/core/onboarding.c
    src/gfx_lcd.c
    src/core/pinmap.c
    src/core/vt100.c
    src/core/xmodem.c
    src/core/i2cdetect.c
    src/core/workbench.c
    src/net.c
    src/netapps.c
    src/credential_vault.c
    src/hal/hal_pico.c
    src/hal/hw_pico.c
)

add_executable(mellivora_picocalc ${MELLIVORA_SOURCES})

target_include_directories(mellivora_picocalc PRIVATE src)

if (CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    # Scope the strict flags to Mellivora sources: the Pico SDK is not
    # warning-clean under -Wundef/-Werror.
    set(MELLIVORA_WARNINGS -Wall -Wextra -Wshadow -Wundef -Wno-unused-parameter)
    if (MELLIVORA_WERROR)
        list(APPEND MELLIVORA_WARNINGS -Werror)
    endif()
    set_source_files_properties(${MELLIVORA_SOURCES}
        PROPERTIES COMPILE_OPTIONS "${MELLIVORA_WARNINGS}")
endif()

option(MELLIVORA_SD_READ_ONLY "Disable SD writes for recovery builds" OFF)
if (MELLIVORA_SD_READ_ONLY)
    target_compile_definitions(mellivora_picocalc PRIVATE MELLIVORA_SD_READ_ONLY=1)
endif()

target_compile_definitions(mellivora_picocalc PRIVATE
    PICO_STACK_SIZE=0x1000
    PICO_MALLOC_PANIC=0
    PICO_DEFAULT_UART_BAUD_RATE=115200
    MELLIVORA_VERSION="${MELLIVORA_VERSION}"
    MELLIVORA_REPOSITORY="${MELLIVORA_REPOSITORY}"
    MAPP_FW_MAJOR=${MELLIVORA_VERSION_MAJOR}
    MAPP_FW_MINOR=${MELLIVORA_VERSION_MINOR}
    MAPP_FW_PATCH=${MELLIVORA_VERSION_PATCH}
)

target_link_libraries(mellivora_picocalc
    pico_stdlib
    pico_multicore
    hardware_spi
    hardware_i2c
    hardware_gpio
    hardware_clocks
    hardware_timer
    hardware_pwm
    hardware_watchdog
    hardware_dma
)

# Pico 2W WiFi support — add CYW43 and lwIP when board supports it
option(MELLIVORA_CYW43_BACKGROUND "Use the threadsafe_background CYW43 driver" OFF)
if (PICO_CYW43_SUPPORTED)
    pico_add_linker_script_override_path(mellivora_picocalc ${CMAKE_CURRENT_LIST_DIR}/linker-vault FILES pico_flash_region.ld)
    target_compile_definitions(mellivora_picocalc PRIVATE PICO_FLASH_ASSUME_CORE1_SAFE=1)
    target_link_libraries(mellivora_picocalc hardware_flash pico_flash pico_rand)
    target_compile_definitions(mellivora_picocalc PRIVATE
        PICO_CYW43_SUPPORTED=1
    )
    if (MELLIVORA_CYW43_BACKGROUND)
        target_link_libraries(mellivora_picocalc
            pico_cyw43_arch_lwip_threadsafe_background
            pico_mbedtls
        )
    else()
        target_link_libraries(mellivora_picocalc
            pico_cyw43_arch_lwip_poll
            pico_mbedtls
        )
    endif()
endif()

# Enable both USB CDC and UART console
pico_enable_stdio_usb(mellivora_picocalc 1)
pico_enable_stdio_uart(mellivora_picocalc 1)

pico_add_extra_outputs(mellivora_picocalc)
