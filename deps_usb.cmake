# Dependencies of app_spotify_remote_usb: those of deps.cmake, with lib_xud in
# place of lib_wifi.
# Libraries in xross are pinned to branches while they are in development.
# lib_xtcp needs the client socket fix of xmos/lib_xtcp pull request #74.
set(APP_DEPENDENT_MODULES   "xross/lib_tls(develop)"
                            "xross/lib_mbedtls(develop)"
                            "xross/lib_xtcp(fix/tcp-client-socket-arg)"
                            "xross/lib_lcd(feature/spi_lcd)"
                            "xmos/lib_jpeg(f9d762928353ea9fc1c053f8d74d3c81e03b7740)"
                            "lib_xud(4.0.1)"
                            "lib_logging(3.4.0)"
                            "lib_xassert(4.3.2)")
