# Libraries in xross are pinned to branches while they are in development.
# lib_xtcp needs the client socket fix of xmos/lib_xtcp pull request #74.
set(APP_DEPENDENT_MODULES   "xross/lib_tls(develop)"
                            "xross/lib_mbedtls(develop)"
                            "xross/lib_wifi(feature/wf200_xk_evk_xu316)"
                            "xross/lib_xtcp(fix/tcp-client-socket-arg)"
                            "xross/lib_lcd(feature/spi_lcd)"
                            "xross/lib_jpeg(b515df327d287e3444e8d3cc01642d65d90691ae)"
                            "lib_logging(3.4.0)"
                            "lib_xassert(4.3.2)")
