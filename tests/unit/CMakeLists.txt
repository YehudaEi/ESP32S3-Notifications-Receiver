cmake_minimum_required(VERSION 3.28.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ynotificator_unit)

set(APP ${CMAKE_CURRENT_LIST_DIR}/../../src)
target_include_directories(app PRIVATE ${APP})
target_compile_definitions(app PRIVATE _POSIX_C_SOURCE=200809L)
target_sources(app PRIVATE
  src/stubs.c
  src/test_link.c
  src/test_misc.c
  src/test_notifications.c
  src/test_protocol.c
  ${APP}/battery/battery_curve.c
  ${APP}/bluetooth/signal.c
  ${APP}/link/link.c
  ${APP}/notifications/icons.c
  ${APP}/notifications/notifications.c
  ${APP}/protocol/protocol.c
  ${APP}/text/bidi.c
  ${APP}/timekeeping/timekeeping.c
)
