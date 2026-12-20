cmake_minimum_required(VERSION 3.21)
include($ENV{XMOS_CMAKE_PATH}/xcommon.cmake)

project(sw_spotify_remote)

add_subdirectory(app_spotify_remote)
add_subdirectory(app_spotify_remote_usb)
