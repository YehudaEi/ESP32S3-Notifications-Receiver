cmake_minimum_required(VERSION 3.28.0)

# The watch is the default. Pass "-b native_sim/native/64" for the simulator.
if(NOT DEFINED BOARD AND NOT DEFINED ENV{BOARD})
  set(BOARD esp32s3_touch_lcd_1_28/esp32s3/procpu)
endif()

# native_sim has no radio: there the phone is played from the shell
if(NOT "${BOARD}$ENV{BOARD}" MATCHES "native_sim")
  list(APPEND EXTRA_CONF_FILE ${CMAKE_CURRENT_LIST_DIR}/bluetooth.conf)
endif()

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ynotificator)

target_include_directories(app PRIVATE src)
# gmtime_r()
target_compile_definitions(app PRIVATE _POSIX_C_SOURCE=200809L)

target_sources(app PRIVATE
  src/main.c
  src/battery/battery.c
  src/battery/battery_curve.c
  src/display/display.c
  src/link/link.c
  src/motion/motion.c
  src/notifications/icons.c
  src/notifications/notifications.c
  src/protocol/protocol.c
  src/settings/app_settings.c
  src/text/bidi.c
  src/timekeeping/timekeeping.c
  src/ui/ui.c
  src/ui/ui_face.c
  src/ui/ui_media.c
  src/ui/ui_notifs.c
  src/ui/ui_overlay.c
  src/ui/ui_quick.c
  src/ui/fonts/font_body.c
  src/ui/fonts/font_clock.c
  src/ui/fonts/font_emoji.c
  src/ui/fonts/font_moon.c
  src/ui/fonts/font_small.c
  src/ui/fonts/font_title.c
  src/watchdog/watchdog.c
)
generate_inc_file_for_target(app src/ui/fonts/emoji.bin
  ${ZEPHYR_BINARY_DIR}/include/generated/emoji.bin.inc)
target_sources_ifdef(CONFIG_BT app PRIVATE src/bluetooth/bluetooth.c src/bluetooth/signal.c)
target_sources_ifdef(CONFIG_APP_SIM app PRIVATE src/sim/sim.c)
