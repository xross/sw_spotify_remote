cmake_minimum_required(VERSION 3.21)
include($ENV{XMOS_CMAKE_PATH}/xcommon.cmake)
project(app_spotify_remote)

set(APP_HW_TARGET           XK-EVK-XU316)

# LwIP options needed for the lib_xtcp build
set(LWIP_OPTS_PATH          "../lwip/contrib/ports/xmos/lib/standard")

include(${CMAKE_CURRENT_LIST_DIR}/../deps.cmake)

# Credentials are kept out of git
foreach(credentials wifi_credentials.h spotify_credentials.h)
    if(NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/src/${credentials})
        message(FATAL_ERROR "app_spotify_remote: src/${credentials} is missing. "
                            "See the README. It is ignored by git; never commit it.")
    endif()
endforeach()

# The Mbed TLS pool (default 96 KB) holds the API and album art connections at
# once: a 96 KB pool runs out decrypting some images.
# SPOTIFY_DISPLAY selects the SPI LCD: ILI9341 (240 x 320, used in landscape)
# or ST7789 (240 x 240)
if(NOT DEFINED SPOTIFY_DISPLAY)
    set(SPOTIFY_DISPLAY ILI9341)
endif()
option(SPOTIFY_TOUCH "Enable the SPI touch controller" ON)
if(SPOTIFY_TOUCH)
    set(display_spi_khz 25000)
else()
    set(display_spi_khz 50000)
endif()

set(APP_INCLUDES            src
                            ../third_party/jsmn)

set(APP_COMPILER_FLAGS      -O2
                            -g
                            -report
                            -lquadflash
                            -DSPOTIFY_DISPLAY_${SPOTIFY_DISPLAY}=1
                            -DSPOTIFY_TOUCH=$<BOOL:${SPOTIFY_TOUCH}>
                            -DDISPLAY_SPI_KHZ=${display_spi_khz}
                            -DMBEDTLS_XCORE_HEAP_SIZE=122880
                            -DDEBUG_PRINT_ENABLE_APP=1
                            -DDEBUG_PRINT_ENABLE_LIB_TLS=1
                            -DDEBUG_PRINT_ENABLE_LIB_WIFI=1
                            -DXASSERT_ENABLE_ASSERTIONS=1
                            -DXASSERT_ENABLE_DEBUG=1)

set(APP_XSCOPE_SRCS         src/config.xscope)

set(XMOS_SANDBOX_DIR        ${CMAKE_CURRENT_LIST_DIR}/../..)

XMOS_REGISTER_APP()
