# Libraries in xross are pinned to branches while they are in development.
# lib_xtcp needs the client socket fix of xmos/lib_xtcp pull request #74.
set(APP_DEPENDENT_MODULES   "xross/lib_tls(main)"
                            "xross/lib_mbedtls(main)"
                            "xross/lib_wifi(feature/wf200_xk_evk_xu316)"
                            "xross/lib_xtcp(fix/tcp-client-socket-arg)"
                            "xross/lib_lcd(feature/spi_lcd)"
                            "lib_logging(3.4.0)"
                            "lib_xassert(4.3.2)")
