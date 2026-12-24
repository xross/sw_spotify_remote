cmake_minimum_required(VERSION 3.21)
include($ENV{XMOS_CMAKE_PATH}/xcommon.cmake)
project(app_spotify_remote_usb)

# The Spotify remote with the network over USB CDC-NCM, in place of WiFi. The
# Spotify client, display and token store are the sources of
# app_spotify_remote; the CDC-NCM class code is from AN02062.

set(APP_HW_TARGET           XK-EVK-XU316)

# LwIP options needed for the lib_xtcp build
set(LWIP_OPTS_PATH          "../lwip/contrib/ports/xmos/lib/standard")

include(${CMAKE_CURRENT_LIST_DIR}/../deps_usb.cmake)

set(SHARED_SRC              ../app_spotify_remote/src)
set(NCM_SRC                 ../third_party/an02062/app_an02062/src)

# Credentials are kept out of git; this version needs no WiFi credentials
if(NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/${SHARED_SRC}/spotify_credentials.h)
    message(FATAL_ERROR "app_spotify_remote_usb: app_spotify_remote/src/spotify_credentials.h is "
                        "missing. See the README. It is ignored by git; never commit it.")
endif()
if(NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/${NCM_SRC}/xud_ncm.xc)
    message(FATAL_ERROR "app_spotify_remote_usb: AN02062 is missing from third_party/an02062. "
                        "Run \"git submodule update --init\".")
endif()

if(NOT DEFINED SPOTIFY_DISPLAY)
    set(SPOTIFY_DISPLAY ILI9341)
endif()
option(SPOTIFY_TOUCH "Enable the SPI touch controller" ON)
if(SPOTIFY_TOUCH)
    set(display_spi_khz 25000)
else()
    set(display_spi_khz 50000)
endif()

# Sources are listed: the directory of AN02062 also holds its uIP demonstration
set(APP_XC_SRCS             src/main.xc
                            src/ncm_ethernet.xc
                            ${SHARED_SRC}/buttons.xc
                            ${SHARED_SRC}/display.xc
                            ${SHARED_SRC}/spotify_app.xc
                            ${SHARED_SRC}/token_store_task.xc
                            ${NCM_SRC}/xud_ncm.xc
                            ${NCM_SRC}/ncm_control.xc)

set(APP_C_SRCS              src/token_flash_qspi.c
                            ${SHARED_SRC}/art.c
                            ${SHARED_SRC}/crc32.c
                            ${SHARED_SRC}/fonts.c
                            ${SHARED_SRC}/http_response.c
                            ${SHARED_SRC}/screen.c
                            ${SHARED_SRC}/spotify.c
                            ${SHARED_SRC}/token_store.c
                            ${SHARED_SRC}/touch.c
                            ${NCM_SRC}/ncm_ntb.c)

# Do not add NCM_SRC: its ethernet.h would hide that of lib_ethernet (see src/ncm.h)
set(APP_INCLUDES            src
                            ${SHARED_SRC}
                            ../third_party/jsmn)

# The USB identity of AN02062, so that the computer keeps its sharing setting
set(APP_COMPILER_FLAGS      -O2
                            -g
                            -report
                            -lquadflash
                            -DSPOTIFY_LINK_USB=1
                            -DNCM_PRODUCT_ID=0x0151
                            -DSPOTIFY_DISPLAY_${SPOTIFY_DISPLAY}=1
                            -DSPOTIFY_TOUCH=$<BOOL:${SPOTIFY_TOUCH}>
                            -DDISPLAY_SPI_KHZ=${display_spi_khz}
                            -DMBEDTLS_XCORE_HEAP_SIZE=122880
                            -DDEBUG_PRINT_ENABLE_APP=1
                            -DDEBUG_PRINT_ENABLE_LIB_TLS=1
                            -DXASSERT_ENABLE_ASSERTIONS=1
                            -DXASSERT_ENABLE_DEBUG=1)

set(APP_XSCOPE_SRCS         src/config.xscope)

set(XMOS_SANDBOX_DIR        ${CMAKE_CURRENT_LIST_DIR}/../..)

XMOS_REGISTER_APP()
